using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;

internal sealed class SaveMenu
{
    private static readonly CultureInfo French = CultureInfo.GetCultureInfo("fr-FR");
    private static readonly object CustomRate = new { Label = "Personnalisé" };
    private const string BindingHint = "Choisis une touche à modifier.";
    private readonly Profiles profiles;
    private readonly GameSetup setup;
    private readonly List<Button> playButtons = new List<Button>();
    private readonly Dictionary<RandomOptions, CheckBox> randomChoices = new Dictionary<RandomOptions, CheckBox>();
    private readonly ComboBox editorShiny;
    private readonly TextBox editorShinyDenominator;
    private readonly List<ComboBox> gamepadLists = new List<ComboBox>();
    private readonly Dictionary<Binding, Button> keyButtons = new Dictionary<Binding, Button>();
    private readonly Dictionary<Binding, ComboBox> speedPadControls = new Dictionary<Binding, ComboBox>();
    private readonly KeyboardScancodes scancodes = new KeyboardScancodes();
    private readonly TextBlock bindingStatus;
    private readonly Brush ink;
    private readonly Brush muted;
    private readonly Brush mint;
    private readonly Brush edge;
    private readonly Brush occupiedEdge = Paint("#519884");
    private readonly Brush occupiedFill = Paint("#17322F");
    private readonly Brush emptyFill = Paint("#152535");
    private Binding pendingBinding;
    private GameSettings settings;
    private readonly MenuGamepad gamepad;
    private bool updatingSettings;
    private bool playing;
    private SaveProfile editedProfile;
    private CancellationTokenSource generation;
    private bool confirmingArchive;
    private bool closeAfterGeneration;

    internal readonly Window Window;

    internal SaveMenu(Profiles profiles)
    {
        this.profiles = profiles;
        using (var stream = typeof(SaveMenu).Assembly.GetManifestResourceStream("Menu.xaml"))
            Window = (Window)XamlReader.Load(stream);

        Window.Width = Math.Min(Window.Width, SystemParameters.WorkArea.Width - 24);
        Window.Height = Math.Min(Window.Height, SystemParameters.WorkArea.Height - 24);

        ink = (Brush)Window.Resources["Ink"];
        muted = (Brush)Window.Resources["Muted"];
        mint = (Brush)Window.Resources["Mint"];
        edge = (Brush)Window.Resources["Edge"];
        bindingStatus = Find<TextBlock>("BindingStatus");
        bindingStatus.Text = BindingHint;
        Window.Icon = LoadImage("Icon.png");
        Find<Image>("GameIcon").Source = Window.Icon;
        Find<Border>("Scene").Background = new ImageBrush(LoadImage("Kalos.png"))
        {
            Stretch = Stretch.UniformToFill,
            AlignmentX = AlignmentX.Center,
            AlignmentY = AlignmentY.Center,
        };

        Find<Button>("Minimize").Click += (sender, args) => Window.WindowState = WindowState.Minimized;
        Find<Button>("Close").Click += (sender, args) => Window.Close();
        Find<Border>("TitleBar").MouseLeftButtonDown += DragTitle;
        Find<RadioButton>("PartiesTab").Checked += (sender, args) => ShowPage(false);
        Find<RadioButton>("SettingsTab").Checked += (sender, args) => ShowPage(true);

        ConnectChoice("Fps30", "between", "false");
        ConnectChoice("Fps60", "between", "true");
        ConnectChoice("VSyncOn", "vsync", "true");
        ConnectChoice("VSyncOff", "vsync", "false");
        ConnectChoice("ResolutionNative", "resolution", "'native'");
        ConnectChoice("Resolution1080", "resolution", "'1920x1080'");

        editorShiny = Find<ComboBox>("EditorShiny");
        editorShinyDenominator = Find<TextBox>("EditorShinyDenominator");
        foreach (var rate in ShinyRate.Choices) editorShiny.Items.Add(rate);
        editorShiny.Items.Add(CustomRate);
        gamepadLists.Add(editorShiny);
        ConnectProfiles();
        AddBindings(Find<StackPanel>("CircleControls"), GameSettings.Circle, "Stick");
        AddBindings(Find<StackPanel>("DpadControls"), GameSettings.DPad, "Croix");
        AddBindings(Find<StackPanel>("ButtonControls"), GameSettings.Buttons, "Bouton");
        AddSpeedBindings(Find<Grid>("SpeedControls"));
        setup = new GameSetup(profiles.Folder);
        Find<Button>("ChooseDump").Click += async (sender, args) =>
        {
            var dialog = new Microsoft.Win32.OpenFileDialog
            {
                Title = "Choisis ta copie déchiffrée de Pokémon X",
                Filter = "Jeu Nintendo 3DS (*.3ds, *.cxi)|*.3ds;*.cxi",
            };
            if (dialog.ShowDialog(Window) == true) await PrepareGame(dialog.FileName);
        };
        Find<Button>("CancelSetup").Click += (sender, args) =>
        {
            if (generation != null) generation.Cancel();
        };
        ShowSetup(!setup.IsReady());

        gamepad = new MenuGamepad(Window.Dispatcher, UseGamepad);
        Window.Closing += (sender, args) =>
        {
            if (generation == null) return;
            args.Cancel = true;
            closeAfterGeneration = true;
            generation.Cancel();
        };
        ComponentDispatcher.ThreadPreprocessMessage += CaptureKey;
        Window.Closed += (sender, args) =>
        {
            ComponentDispatcher.ThreadPreprocessMessage -= CaptureKey;
            gamepad.Stop();
        };
        Window.Deactivated += (sender, args) =>
        {
            EndBinding(BindingHint);
            gamepad.Pause();
        };
        Window.Activated += (sender, args) =>
        {
            if (settings != null) RefreshSettings();
            if (!playing) gamepad.Start();
        };
    }

    private T Find<T>(string name) where T : class
    {
        return (T)Window.FindName(name);
    }

    private void ShowSetup(bool needed)
    {
        Find<StackPanel>("SetupPage").Visibility = needed ? Visibility.Visible : Visibility.Collapsed;
        Find<Border>("Navigation").Visibility = needed ? Visibility.Collapsed : Visibility.Visible;
        Find<StackPanel>("PartiesOverview").Visibility = needed ? Visibility.Collapsed : Visibility.Visible;
        if (!needed) RefreshSlots();
    }

    private async Task PrepareGame(string dump)
    {
        if (generation != null || playing) return;
        var message = Find<TextBlock>("SetupMessage");
        var status = Find<TextBlock>("SetupStatus");
        var bar = Find<ProgressBar>("SetupProgress");
        var choose = Find<Button>("ChooseDump");
        var busy = Find<StackPanel>("SetupBusy");
        generation = new CancellationTokenSource();
        var token = generation.Token;
        choose.Visibility = Visibility.Collapsed;
        busy.Visibility = Visibility.Visible;
        message.Text = "";
        status.Text = "Lecture du jeu…";
        bar.IsIndeterminate = true;
        bar.Value = 0;
        try
        {
            if (profiles.IsPlayerOpen()) throw new InvalidOperationException("Ferme le jeu avant de le préparer.");
            var progress = new Progress<int>(percent =>
            {
                if (token.IsCancellationRequested || percent < bar.Value) return;
                bar.IsIndeterminate = false;
                bar.Value = percent;
                status.Text = percent == 100 ? "Finalisation…" : "Compilation du jeu · " + percent + " %";
            });
            await Task.Run(() => setup.Prepare(dump, progress, token));
            ShowSetup(false);
            FocusParties();
        }
        catch (OperationCanceledException) { message.Text = "Préparation annulée. Tu peux reprendre quand tu veux."; }
        catch (Exception error) { message.Text = error.Message; }
        finally
        {
            generation.Dispose();
            generation = null;
            busy.Visibility = Visibility.Collapsed;
            choose.Visibility = Visibility.Visible;
            if (closeAfterGeneration) Window.Close();
        }
    }

    private static BitmapImage LoadImage(string name)
    {
        using (var stream = typeof(SaveMenu).Assembly.GetManifestResourceStream(name))
        {
            var image = new BitmapImage();
            image.BeginInit();
            image.CacheOption = BitmapCacheOption.OnLoad;
            image.StreamSource = stream;
            image.EndInit();
            image.Freeze();
            return image;
        }
    }

    private static Brush Paint(string value)
    {
        var brush = new SolidColorBrush((Color)ColorConverter.ConvertFromString(value));
        brush.Freeze();
        return brush;
    }

    private void DragTitle(object sender, MouseButtonEventArgs args)
    {
        for (var item = args.OriginalSource as DependencyObject; item != null && item != sender; item = VisualTreeHelper.GetParent(item))
        {
            if (item is ButtonBase) return;
        }
        if (args.LeftButton == MouseButtonState.Pressed) Window.DragMove();
    }

    private void ShowPage(bool showSettings)
    {
        EndBinding(BindingHint);
        Find<ScrollViewer>("PartiesPage").Visibility = showSettings ? Visibility.Collapsed : Visibility.Visible;
        Find<ScrollViewer>("SettingsPage").Visibility = showSettings ? Visibility.Visible : Visibility.Collapsed;
        if (showSettings) RefreshSettings();
    }

    private void UseGamepad(PadInput input)
    {
        if (!Window.IsActive || playing) return;
        if (Find<StackPanel>("SetupPage").IsVisible)
        {
            if (generation == null && (input & PadInput.Confirm) != 0)
                Find<Button>("ChooseDump").RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
            else if (generation != null && (input & PadInput.Back) != 0) generation.Cancel();
            return;
        }
        if (pendingBinding != null)
        {
            if ((input & PadInput.Back) != 0) EndBinding(BindingHint);
            return;
        }

        foreach (var list in gamepadLists)
        {
            if (!list.IsDropDownOpen) continue;
            if ((input & (PadInput.Back | PadInput.Confirm)) != 0) list.IsDropDownOpen = false;
            else
            {
                if ((input & PadInput.Up) != 0) list.SelectedIndex = Math.Max(0, list.SelectedIndex - 1);
                else if ((input & PadInput.Down) != 0) list.SelectedIndex = Math.Min(list.Items.Count - 1, list.SelectedIndex + 1);
                var item = list.ItemContainerGenerator.ContainerFromItem(list.SelectedItem) as ComboBoxItem;
                if (item != null) item.BringIntoView();
            }
            return;
        }

        var partiesTab = Find<RadioButton>("PartiesTab");
        var settingsTab = Find<RadioButton>("SettingsTab");
        if (partiesTab.IsChecked == true && Find<StackPanel>("ProfileEditor").IsVisible && (input & PadInput.Back) != 0)
        {
            CancelEditor();
            return;
        }
        if (generation == null && (input & (PadInput.PreviousTab | PadInput.Back)) != 0)
        {
            partiesTab.IsChecked = true;
            FocusParties();
            return;
        }
        if (generation == null && (input & PadInput.NextTab) != 0)
        {
            settingsTab.IsChecked = true;
            (settings != null && settings.Between ? Find<RadioButton>("Fps60") : Find<RadioButton>("Fps30")).Focus();
            return;
        }

        var focused = Keyboard.FocusedElement as FrameworkElement;
        if (focused == null || !focused.IsVisible)
        {
            if (partiesTab.IsChecked == true) FocusParties();
            else Find<RadioButton>("Fps30").Focus();
            return;
        }
        if (focused == editorShinyDenominator)
        {
            if ((input & PadInput.Confirm) != 0)
            {
                Find<Button>("EditorSubmit").Focus();
                return;
            }
            if ((input & (PadInput.Left | PadInput.Right)) != 0)
            {
                var rate = ShinyRate.ParseCustom(editorShinyDenominator.Text);
                var step = (input & PadInput.Right) != 0 ? 1 : -1;
                var next = (rate != null ? rate.Denominator : 0) + step;
                if (next < 1) next = ShinyRate.Maximum;
                if (next > ShinyRate.Maximum) next = 1;
                editorShinyDenominator.Text = next.ToString(CultureInfo.InvariantCulture);
                editorShinyDenominator.SelectAll();
                return;
            }
        }
        if ((input & PadInput.Confirm) != 0)
        {
            if (focused == Find<Button>("Close") || focused == Find<Button>("Minimize")) return;
            var radio = focused as RadioButton;
            var check = focused as CheckBox;
            var button = focused as Button;
            var combo = focused as ComboBox;
            if (radio != null) radio.IsChecked = true;
            else if (check != null && check.IsEnabled) check.IsChecked = check.IsChecked != true;
            else if (button != null && button.IsEnabled) button.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
            else if (combo != null && combo.IsEnabled) combo.IsDropDownOpen = true;
            return;
        }

        if ((input & PadInput.Up) != 0) focused.MoveFocus(new TraversalRequest(FocusNavigationDirection.Up));
        else if ((input & PadInput.Down) != 0) focused.MoveFocus(new TraversalRequest(FocusNavigationDirection.Down));
        else if ((input & PadInput.Left) != 0) focused.MoveFocus(new TraversalRequest(FocusNavigationDirection.Left));
        else if ((input & PadInput.Right) != 0) focused.MoveFocus(new TraversalRequest(FocusNavigationDirection.Right));
    }

    private void ConnectProfiles()
    {
        Find<Button>("NewProfile").Click += (sender, args) => OpenEditor(null);
        Find<Button>("EditorCancel").Click += (sender, args) => CancelEditor();
        Find<Button>("EditorSubmit").Click += (sender, args) => SubmitEditor();
        Find<Button>("EditorDelete").Click += (sender, args) =>
        {
            confirmingArchive = true;
            Find<TextBlock>("ArchivePrompt").Text = "Supprimer « " + editedProfile.Name + " » ?";
            ShowEditorMode();
            // The safer action is focused when opening the confirmation.
            Find<Button>("EditorCancel").Focus();
        };
        Find<TextBox>("EditorName").KeyDown += SubmitOnEnter;
        editorShinyDenominator.KeyDown += SubmitOnEnter;
        editorShinyDenominator.TextChanged += (sender, args) => SetEditorStatus(null);
        editorShiny.SelectionChanged += (sender, args) =>
        {
            Find<StackPanel>("EditorShinyCustom").Visibility =
                editorShiny.SelectedItem == CustomRate ? Visibility.Visible : Visibility.Collapsed;
            SetEditorStatus(null);
        };
        editorShiny.DropDownClosed += (sender, args) =>
        {
            if (editorShiny.SelectedItem != CustomRate) return;
            editorShinyDenominator.Focus();
            editorShinyDenominator.SelectAll();
        };

        randomChoices.Add(RandomOptions.Starters, Find<CheckBox>("RandomStarters"));
        randomChoices.Add(RandomOptions.Wild, Find<CheckBox>("RandomWild"));
        randomChoices.Add(RandomOptions.Trainers, Find<CheckBox>("RandomTrainers"));
        randomChoices.Add(RandomOptions.Static, Find<CheckBox>("RandomStatic"));
        randomChoices.Add(RandomOptions.FieldItems, Find<CheckBox>("RandomField"));
        randomChoices.Add(RandomOptions.Shops, Find<CheckBox>("RandomShops"));
        foreach (var choice in randomChoices.Values)
        {
            choice.Checked += (sender, args) => UpdateRandomHint();
            choice.Unchecked += (sender, args) => UpdateRandomHint();
        }
    }

    private void SubmitOnEnter(object sender, KeyEventArgs args)
    {
        if (args.Key != Key.Enter) return;
        args.Handled = true;
        SubmitEditor();
    }

    private void RefreshSlots()
    {
        var rows = Find<StackPanel>("SaveSlots");
        rows.Children.Clear();
        playButtons.Clear();
        for (var slot = 1; slot <= Profiles.Count; slot++)
        {
            var profile = profiles.Get(slot);
            if (profile != null) rows.Children.Add(CreateSlotRow(profile));
        }
        var hasRoom = playButtons.Count < Profiles.Count;
        Find<Button>("NewProfile").Visibility = hasRoom ? Visibility.Visible : Visibility.Collapsed;
        Find<TextBlock>("ProfileCapacity").Visibility = hasRoom ? Visibility.Collapsed : Visibility.Visible;
    }

    private Border CreateSlotRow(SaveProfile profile)
    {
        var row = new Grid();
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

        var labels = new StackPanel { VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 10, 0) };
        labels.Children.Add(new TextBlock
        {
            Text = profile.Name, FontSize = 17, FontWeight = FontWeights.SemiBold, Foreground = ink,
            TextTrimming = TextTrimming.CharacterEllipsis, ToolTip = profile.Name,
        });
        var detail = profile.LastSaved.HasValue ? profile.LastSaved.Value.ToString("'Sauvegardée le' d MMM 'à' HH:mm", French)
            : "À commencer";
        if (profile.Options != 0) detail = profile.LastSaved.HasValue ? "Partie randomisée" : "Randomisée, à commencer";
        if (profile.NeedsAttention) detail = "Partie à vérifier";
        var subtitle = detail;
        if (!profile.NeedsAttention)
            subtitle = (profile.Options != 0 ? "Randomisée" : "Classique") + " · Shiny " + profile.Rate.Label;
        labels.Children.Add(new TextBlock
        {
            Text = subtitle, ToolTip = subtitle == detail ? detail : subtitle + "\n" + detail,
            FontSize = 12, Foreground = muted, Margin = new Thickness(0, 2, 0, 0),
            TextTrimming = TextTrimming.CharacterEllipsis,
        });
        row.Children.Add(labels);

        var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        var play = new Button
        {
            Style = (Style)Window.Resources["QuietButton"], Content = profile.LastSaved.HasValue ? "Continuer" : "Jouer",
            Background = occupiedFill, BorderBrush = occupiedEdge, Foreground = mint, Height = 34,
        };
        AutomationProperties.SetName(play, play.Content + " " + profile.Name);
        play.Click += (sender, args) => Play(profile.Slot);
        playButtons.Add(play);
        actions.Children.Add(play);

        var manage = new Button
        {
            Style = (Style)Window.Resources["QuietButton"], Content = "Gérer", Height = 34, Margin = new Thickness(6, 0, 0, 0),
        };
        AutomationProperties.SetName(manage, "Gérer " + profile.Name);
        manage.Click += (sender, args) => OpenEditor(profile);
        actions.Children.Add(manage);
        Grid.SetColumn(actions, 1);
        row.Children.Add(actions);
        return new Border
        {
            Child = row, Height = 68, CornerRadius = new CornerRadius(8), BorderThickness = new Thickness(1),
            BorderBrush = edge, Background = emptyFill, Margin = new Thickness(0, 0, 0, 9), Padding = new Thickness(14, 0, 12, 0),
        };
    }

    private void FocusParties()
    {
        if (Find<StackPanel>("ProfileEditor").IsVisible)
        {
            (generation != null || confirmingArchive ? Find<Button>("EditorCancel") : Find<Button>("EditorSubmit")).Focus();
        }
        else if (playButtons.Count > 0) playButtons[0].Focus();
        else Find<Button>("NewProfile").Focus();
    }

    private void OpenEditor(SaveProfile profile)
    {
        if (generation != null || playing) return;
        var slot = profile != null ? profile.Slot : profiles.FirstFree();
        if (slot == 0) return;
        editedProfile = profile;
        confirmingArchive = false;
        var name = Find<TextBox>("EditorName");
        name.Text = profile != null ? profile.Name : "Partie " + slot;
        var rate = profile != null ? profile.Rate : ShinyRate.Choices[0];
        editorShiny.SelectedItem = editorShiny.Items.Contains(rate) ? rate : CustomRate;
        editorShinyDenominator.Text = (rate.Denominator == 0 ? ShinyRate.Maximum : rate.Denominator)
            .ToString(CultureInfo.InvariantCulture);
        foreach (var choice in randomChoices.Values) choice.IsChecked = false;
        UpdateRandomHint();

        Find<StackPanel>("PartiesOverview").Visibility = Visibility.Collapsed;
        Find<StackPanel>("ProfileEditor").Visibility = Visibility.Visible;
        ShowEditorMode();
        Find<Button>("EditorSubmit").Focus();
    }

    private RandomOptions SelectedRandomOptions()
    {
        var options = RandomOptions.None;
        foreach (var choice in randomChoices)
            if (choice.Value.IsChecked == true) options |= choice.Key;
        return options;
    }

    private void UpdateRandomHint()
    {
        Find<TextBlock>("RandomHint").Text = SelectedRandomOptions() == 0
            ? "Laisse les cases décochées pour jouer en classique."
            : "Les objets clés et les CS sont conservés. Compte environ 1,7 Go sur le disque.";
    }

    private void ShowEditorMode()
    {
        var create = editedProfile == null;
        var random = !create && editedProfile.Options != 0;
        Find<TextBlock>("EditorTitle").Text = confirmingArchive ? "Supprimer la partie" : create ? "Nouvelle partie" : "Gérer la partie";
        Find<StackPanel>("EditorForm").Visibility = confirmingArchive ? Visibility.Collapsed : Visibility.Visible;
        Find<StackPanel>("ArchiveConfirmation").Visibility = confirmingArchive ? Visibility.Visible : Visibility.Collapsed;
        Find<Border>("EditorRandom").Visibility = create ? Visibility.Visible : Visibility.Collapsed;
        var summary = Find<TextBlock>("EditorRandomSummary");
        summary.Visibility = random ? Visibility.Visible : Visibility.Collapsed;
        if (random)
        {
            var categories = new List<string>();
            foreach (var choice in randomChoices)
                if ((editedProfile.Options & choice.Key) != 0) categories.Add((string)choice.Value.Content);
            summary.Text = "Partie randomisée\n" + string.Join(", ", categories);
        }
        var submit = Find<Button>("EditorSubmit");
        submit.Content = confirmingArchive ? "Confirmer la suppression" : create ? "Créer et jouer" : "Enregistrer";
        submit.Foreground = confirmingArchive ? Paint("#FFC1B6") : mint;
        Find<Button>("EditorDelete").Visibility = create || confirmingArchive ? Visibility.Collapsed : Visibility.Visible;
        SetEditorStatus(null);
    }

    private void SetEditorStatus(string message)
    {
        var status = Find<TextBlock>("EditorStatus");
        status.Text = message;
        status.Visibility = string.IsNullOrEmpty(message) ? Visibility.Collapsed : Visibility.Visible;
    }

    private void CancelEditor()
    {
        if (generation != null)
        {
            generation.Cancel();
            return;
        }
        if (confirmingArchive)
        {
            confirmingArchive = false;
            ShowEditorMode();
            Find<Button>("EditorDelete").Focus();
            return;
        }
        CloseEditor();
    }

    private void CloseEditor()
    {
        Find<StackPanel>("ProfileEditor").Visibility = Visibility.Collapsed;
        Find<StackPanel>("PartiesOverview").Visibility = Visibility.Visible;
        editedProfile = null;
        confirmingArchive = false;
        RefreshSlots();
        FocusParties();
    }

    private async void SubmitEditor()
    {
        if (generation != null || playing) return;
        var name = Find<TextBox>("EditorName").Text;
        try
        {
            if (confirmingArchive && editedProfile != null)
            {
                profiles.Archive(editedProfile.Slot);
                CloseEditor();
                return;
            }
            var rate = editorShiny.SelectedItem == CustomRate
                ? ShinyRate.ParseCustom(editorShinyDenominator.Text) : editorShiny.SelectedItem as ShinyRate;
            if (rate == null)
            {
                SetEditorStatus("Pour le taux de shiny, saisis un nombre entier de 1 à 4 096.");
                editorShinyDenominator.Focus();
                editorShinyDenominator.SelectAll();
                return;
            }
            if (editedProfile != null)
            {
                profiles.Update(editedProfile.Slot, name, rate);
                CloseEditor();
                return;
            }

            var options = SelectedRandomOptions();
            generation = new CancellationTokenSource();
            SetGenerationInProgress(true);
            try
            {
                var token = generation.Token;
                var slot = await Task.Run(() => profiles.Create(name, options, rate, token));
                CloseEditor();
                if (!closeAfterGeneration) Play(slot);
            }
            finally
            {
                generation.Dispose();
                generation = null;
                SetGenerationInProgress(false);
                if (closeAfterGeneration) Window.Close();
            }
        }
        catch (OperationCanceledException)
        {
            SetEditorStatus("Création annulée.");
        }
        catch (Exception error)
        {
            SetEditorStatus(error.Message);
        }
    }

    private void SetGenerationInProgress(bool busy)
    {
        Find<RadioButton>("SettingsTab").IsEnabled = !busy;
        Find<StackPanel>("EditorForm").IsEnabled = !busy;
        Find<Button>("EditorSubmit").IsEnabled = !busy;
        Find<ProgressBar>("EditorProgress").Visibility = busy ? Visibility.Visible : Visibility.Collapsed;
        if (busy)
        {
            SetEditorStatus("Préparation de la partie en cours.");
            Find<Button>("EditorCancel").Focus();
        }
        else SetEditorStatus(null);
    }


    private void ConnectChoice(string element, string key, string value)
    {
        Find<RadioButton>(element).Checked += (sender, args) =>
        {
            if (!updatingSettings) Store("video", new Dictionary<string, string> { { key, value } });
        };
    }

    private void RefreshSettings()
    {
        updatingSettings = true;
        try
        {
            settings = profiles.ReadSettings();
            Find<RadioButton>("Fps30").IsChecked = !settings.Between;
            Find<RadioButton>("Fps60").IsChecked = settings.Between;
            Find<RadioButton>("VSyncOn").IsChecked = settings.VSync;
            Find<RadioButton>("VSyncOff").IsChecked = !settings.VSync;
            Find<RadioButton>("ResolutionNative").IsChecked = settings.Resolution == "native";
            Find<RadioButton>("Resolution1080").IsChecked = settings.Resolution == "1920x1080";
            Find<TextBlock>("ResolutionDetails").Text = settings.Resolution == "native" || settings.Resolution == "1920x1080"
                ? "Native correspond à 400 × 240 pour l’écran du haut."
                : "Résolution en cours " + settings.Resolution;
            RefreshBindings();
            foreach (var pair in speedPadControls) pair.Value.SelectedValue = settings.PadSpeed[pair.Key.Name];
        }
        catch (Exception error)
        {
            settings = null;
            bindingStatus.Text = error.Message;
        }
        finally
        {
            updatingSettings = false;
        }
    }

    private void AddBindings(Panel parent, Binding[] group, string groupName)
    {
        foreach (var binding in group)
        {
            var row = new Grid { Height = 34, Margin = new Thickness(0, 1, 0, 1) };
            var label = new TextBlock { Text = binding.Label, Foreground = muted, VerticalAlignment = VerticalAlignment.Center };
            row.Children.Add(label);
            var button = new Button
            {
                Width = 106,
                Height = 28,
                Padding = new Thickness(5, 0, 5, 0),
                HorizontalAlignment = HorizontalAlignment.Right,
                VerticalAlignment = VerticalAlignment.Center,
                Style = (Style)Window.Resources["QuietButton"],
                FontSize = 12,
                Tag = groupName + " " + binding.Label,
            };
            button.Click += (sender, args) => BeginBinding(binding);
            row.Children.Add(button);
            parent.Children.Add(row);
            keyButtons.Add(binding, button);
        }
    }

    private void AddSpeedBindings(Grid grid)
    {
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(46) });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(103) });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });

        var keyboardLabel = new TextBlock { Text = "Clavier", Foreground = muted };
        var gamepadLabel = new TextBlock { Text = "Manette", Foreground = muted, Margin = new Thickness(9, 0, 0, 0) };
        Grid.SetColumn(keyboardLabel, 1);
        Grid.SetColumn(gamepadLabel, 2);
        grid.Children.Add(keyboardLabel);
        grid.Children.Add(gamepadLabel);

        foreach (var binding in GameSettings.Speed)
        {
            var row = grid.RowDefinitions.Count;
            grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(36) });
            var label = new TextBlock { Text = binding.Label, Foreground = ink, VerticalAlignment = VerticalAlignment.Center };
            var keyboard = new Button
            {
                Height = 28, Style = (Style)Window.Resources["QuietButton"],
                Tag = "Accélération " + binding.Label, Padding = new Thickness(5, 0, 5, 0),
            };
            keyboard.Click += (sender, args) => BeginBinding(binding);
            keyButtons.Add(binding, keyboard);
            var pad = new ComboBox
            {
                Height = 28, Width = 172, HorizontalAlignment = HorizontalAlignment.Left,
                Margin = new Thickness(9, 0, 0, 0), ItemsSource = PadShortcut.Choices,
                DisplayMemberPath = "Label", SelectedValuePath = "Value",
                Style = (Style)Window.Resources["ShortcutCombo"],
            };
            AutomationProperties.SetName(pad, "Manette, accélération " + binding.Label);
            pad.DropDownOpened += (sender, args) => EndBinding(BindingHint);
            pad.SelectionChanged += (sender, args) =>
            {
                var choice = args.AddedItems.Count == 0 ? null : args.AddedItems[0] as PadShortcut;
                if (!updatingSettings && settings != null && choice != null)
                    StorePadShortcut(binding, choice.Value);
            };
            speedPadControls.Add(binding, pad);
            gamepadLists.Add(pad);
            Grid.SetRow(label, row);
            Grid.SetRow(keyboard, row);
            Grid.SetRow(pad, row);
            Grid.SetColumn(keyboard, 1);
            Grid.SetColumn(pad, 2);
            grid.Children.Add(label);
            grid.Children.Add(keyboard);
            grid.Children.Add(pad);
        }
    }

    private void StorePadShortcut(Binding binding, string value)
    {
        var previous = settings.PadSpeed[binding.Name];
        if (value == previous) return;
        var changes = new Dictionary<string, string> { { binding.Name, TomlSettings.Quote(value) } };
        if (value.Length != 0)
        {
            foreach (var other in GameSettings.Speed)
            {
                if (other != binding && settings.PadSpeed[other.Name] == value)
                {
                    changes.Add(other.Name, TomlSettings.Quote(previous));
                    break;
                }
            }
        }
        Store("gamepad", changes);
    }

    private void RefreshBindings()
    {
        if (settings == null) return;
        foreach (var pair in keyButtons)
        {
            var editing = pair.Key == pendingBinding;
            var label = scancodes.DisplayName(settings.Keys[pair.Key.Name]);
            pair.Value.Content = editing ? "En attente" : label;
            pair.Value.Foreground = editing ? mint : ink;
            AutomationProperties.SetName(pair.Value, pair.Value.Tag + ", " + label);
        }
    }

    private void BeginBinding(Binding binding)
    {
        if (settings == null) return;
        pendingBinding = binding;
        bindingStatus.Text = "Appuie sur une touche pour « " + keyButtons[binding].Tag + " ». Échap pour annuler.";
        RefreshBindings();
    }

    private void EndBinding(string message)
    {
        if (pendingBinding == null) return;
        pendingBinding = null;
        bindingStatus.Text = message;
        RefreshBindings();
    }

    private void CaptureKey(ref MSG message, ref bool handled)
    {
        if (pendingBinding == null || !Window.IsActive || (message.message != 0x100 && message.message != 0x104))
            return;

        handled = true;
        var flags = unchecked((int)message.lParam.ToInt64());
        if ((flags & (1 << 30)) != 0) return; // Windows keyboard autorepeat.
        var key = scancodes.FromMessage(flags, (uint)message.wParam.ToInt64());
        switch (key)
        {
            case "Escape":
                EndBinding(BindingHint);
                return;
            case "F1":
            case "F11":
            case "Tab":
            case "AC Back":
            case "Left GUI":
            case "Right GUI":
                bindingStatus.Text = "Cette touche est réservée. Choisis-en une autre.";
                return;
            case null:
                bindingStatus.Text = "Cette touche n’est pas reconnue. Choisis-en une autre.";
                return;
        }

        var binding = pendingBinding;
        var previous = settings.Keys[binding.Name];
        var changes = new Dictionary<string, string> { { binding.Name, TomlSettings.Quote(key) } };
        var feedback = BindingHint;
        if (!string.Equals(key, previous, StringComparison.OrdinalIgnoreCase))
        {
            foreach (var other in keyButtons.Keys)
            {
                if (other == binding || !string.Equals(settings.Keys[other.Name], key, StringComparison.OrdinalIgnoreCase))
                    continue;

                if (string.IsNullOrEmpty(previous) || changes.Count > 1)
                {
                    bindingStatus.Text = "Cette touche est déjà utilisée. Choisis-en une autre.";
                    return;
                }
                changes.Add(other.Name, TomlSettings.Quote(previous));
                feedback = "Touches échangées entre « " + keyButtons[binding].Tag + " » et « " + keyButtons[other].Tag + " ».";
            }
        }

        EndBinding(feedback);
        Store("keyboard", changes);
    }

    private void Store(string section, Dictionary<string, string> changes)
    {
        try
        {
            profiles.UpdateSettings(section, changes);
        }
        catch (Exception error)
        {
            MessageBox.Show(Window, error.Message, Window.Title, MessageBoxButton.OK, MessageBoxImage.Error);
        }
        RefreshSettings();
    }

    private async void Play(int slot)
    {
        if (playing) return;
        if (profiles.IsPlayerOpen())
        {
            MessageBox.Show(Window, "Ferme la fenêtre du jeu pour ouvrir une autre sauvegarde.", Window.Title);
            return;
        }

        try
        {
            playing = true;
            var config = profiles.Prepare(slot);
            var start = new ProcessStartInfo(profiles.Player, "--config \"" + config + "\"")
            {
                WorkingDirectory = profiles.Folder,
                UseShellExecute = false,
                CreateNoWindow = true,
            };
            gamepad.Stop();
            using (var game = Process.Start(start))
            {
                Window.Hide();
                await Task.Run((Action)game.WaitForExit);
                Window.Show();
                if (game.ExitCode != 0)
                    MessageBox.Show(Window, "Le jeu s’est arrêté avec le code " + game.ExitCode + ".", Window.Title);
            }
        }
        catch (Exception error)
        {
            Window.Show();
            MessageBox.Show(Window, error.Message, Window.Title, MessageBoxButton.OK, MessageBoxImage.Error);
        }
        finally
        {
            playing = false;
            RefreshSlots();
            Window.Activate();
            if (Window.IsActive) gamepad.Start();
        }
    }
}

internal sealed class KeyboardScancodes
{
    private readonly Dictionary<int, string> names = new Dictionary<int, string>();
    private readonly Dictionary<string, int> codes = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);

    internal KeyboardScancodes()
    {
        using (var stream = typeof(KeyboardScancodes).Assembly.GetManifestResourceStream("Scancodes.tsv"))
        using (var reader = new StreamReader(stream))
        {
            string line;
            while ((line = reader.ReadLine()) != null)
            {
                var fields = line.Split('\t');
                var index = int.Parse(fields[0], NumberStyles.HexNumber, CultureInfo.InvariantCulture);
                names.Add(index, fields[1]);
                if (!codes.ContainsKey(fields[1])) codes.Add(fields[1], index);
            }
        }
    }

    // See WindowsScanCodeToSDLScanCode in the player's SDL Windows backend.
    internal string FromMessage(int flags, uint virtualKey)
    {
        var scan = (flags >> 16) & 0x7f;
        var extended = (flags & (1 << 24)) != 0;
        if (scan == 0)
        {
            var translated = MapVirtualKey(virtualKey, 4); // MAPVK_VK_TO_VSC_EX
            scan = (int)(translated & 0xff);
            extended = (translated & 0xff00) != 0;
            if (translated == 0xe11d) scan = 0x46;
        }
        else if (scan == 0x45 && !extended)
        {
            scan = 0x46; // Pause.
            extended = true;
        }
        string name;
        return names.TryGetValue(scan | (extended ? 0x80 : 0), out name) ? name : null;
    }

    internal string DisplayName(string name)
    {
        switch (name)
        {
            case "": return "Aucune";
            case "Up": return "Flèche haut";
            case "Down": return "Flèche bas";
            case "Left": return "Flèche gauche";
            case "Right": return "Flèche droite";
            case "Return": return "Entrée";
            case "Space": return "Espace";
            case "Backspace": return "Retour arrière";
        }
        if (name.StartsWith("Keypad ", StringComparison.OrdinalIgnoreCase))
            return "Pavé " + name.Substring(7);

        int index;
        if (!codes.TryGetValue(name, out index)) return name;
        var display = new StringBuilder(32);
        var flags = ((index & 0x7f) << 16) | ((index & 0x80) << 17);
        return GetKeyNameText(flags, display, display.Capacity) > 0 ? display.ToString() : name;
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern int GetKeyNameText(int lParam, StringBuilder text, int length);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern uint MapVirtualKey(uint code, uint kind);
}
