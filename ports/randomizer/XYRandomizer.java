import com.dabomstew.pkrandom.FileFunctions;
import com.dabomstew.pkrandom.RandomSource;
import com.dabomstew.pkrandom.Randomizer;
import com.dabomstew.pkrandom.RomFunctions;
import com.dabomstew.pkrandom.Settings;
import com.dabomstew.pkrandom.pokemon.ExpCurve;
import com.dabomstew.pkrandom.pokemon.Move;
import com.dabomstew.pkrandom.pokemon.Pokemon;
import com.dabomstew.pkrandom.romhandlers.Gen6RomHandler;
import java.io.IOException;
import java.io.PrintStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.ResourceBundle;

public final class XYRandomizer {
    // Keep these options in sync with RandomOptions in the launcher.
    private static final int STARTERS = 1, WILD = 2, TRAINERS = 4, STATIC = 8, FIELD = 16, SHOPS = 32;

    public static void main(String[] args) throws IOException {
        if (args.length != 5) throw new IllegalArgumentException("Expected input, output, log, options and seed");
        int options = Integer.parseInt(args[3]);
        long seed = Long.parseLong(args[4]);
        if (options < 1 || options >= 64) throw new IllegalArgumentException("Invalid randomizer options");
        Path input = Path.of(args[0]).toRealPath();
        Path output = Path.of(args[1]).toAbsolutePath().normalize();
        if (Files.exists(output)) throw new IOException("Output already exists");

        Gen6RomHandler.Factory factory = new Gen6RomHandler.Factory();
        if (!factory.isLoadable(input.toString())) throw new IOException("Unsupported Gen 6 dump");
        Gen6RomHandler handler = new PlayableStarterHandler();
        if (!handler.loadRom(input.toString()) || !handler.isRomValid())
            throw new IOException("ZX could not verify the decrypted base game");

        Settings settings = new Settings();
        settings.setCustomNames(FileFunctions.getCustomNames());
        settings.setSelectedEXPCurve(ExpCurve.MEDIUM_FAST);
        settings.setRomName(handler.getROMName());
        if ((options & STARTERS) != 0) settings.setStartersMod(false, false, false, true);
        if ((options & WILD) != 0) {
            settings.setWildPokemonMod(false, false, true, false);
            settings.setWildPokemonRestrictionMod(false, true, false, false);
            settings.setBlockWildLegendaries(true);
        }
        if ((options & TRAINERS) != 0) {
            settings.setTrainersMod(false, true);
            settings.setTrainersUsePokemonOfSimilarStrength(true);
            settings.setTrainersBlockLegendaries(true);
            settings.setTrainersBlockEarlyWonderGuard(true);
        }
        if ((options & STATIC) != 0) {
            settings.setStaticPokemonMod(false, true);
            settings.setAllowStaticAltFormes(false);
            settings.setSwapStaticMegaEvos(false);
        }
        if ((options & FIELD) != 0) {
            settings.setFieldItemsMod(false, false, true);
            settings.setBanBadRandomFieldItems(true);
        }
        if ((options & SHOPS) != 0) {
            settings.setShopItemsMod(false, false, true);
            settings.setBanBadRandomShopItems(true);
            settings.setGuaranteeEvolutionItems(true);
        }
        // Keep the original HMs while ensuring a randomized team can use them.
        if ((options & (STARTERS | WILD | STATIC)) != 0) settings.setFullHMCompat(true);
        if ((options & (STARTERS | TRAINERS)) != 0) settings.setRivalCarriesStarterThroughout(true);
        settings.tweakForRom(handler);
        ResourceBundle bundle = ResourceBundle.getBundle("com/dabomstew/pkrandom/newgui/Bundle");
        try (PrintStream log = new PrintStream(Files.newOutputStream(Path.of(args[2])), false, StandardCharsets.UTF_8)) {
            new Randomizer(settings, handler, bundle, false).randomize(output.toString(), log, seed);
            if (log.checkError()) throw new IOException("Couldn't write the randomization log");
        }
        if (!Files.isRegularFile(output)) throw new IOException("No randomized game was produced");
    }

    private static final class PlayableStarterHandler extends Gen6RomHandler {
        private List<Pokemon> passiveStarters = Collections.emptyList();

        PlayableStarterHandler() {
            super(RandomSource.instance(), System.err);
        }

        @Override public void randomizeBasicTwoEvosStarters(Settings settings) {
            var movesets = getMovesLearnt();
            var moves = getMoves();
            var passive = new ArrayList<Pokemon>();
            for (Pokemon pokemon : getPokemon()) {
                if (pokemon == null || !movesets.containsKey(pokemon.number)) continue;
                boolean canAttack = false;
                for (int moveId : RomFunctions.getMovesAtLevel(pokemon.number, movesets, 5)) {
                    if (moveId == 0) continue;
                    Move move = moves.get(moveId);
                    if (move != null && move.power > 1) {
                        canAttack = true;
                        break;
                    }
                }
                if (!canAttack) passive.add(pokemon);
            }
            passiveStarters = passive;
            try {
                super.randomizeBasicTwoEvosStarters(settings);
            } finally {
                passiveStarters = Collections.emptyList();
            }
        }

        @Override public List<Pokemon> getBannedFormesForPlayerPokemon() {
            var banned = super.getBannedFormesForPlayerPokemon();
            banned.addAll(passiveStarters);
            return banned;
        }
    }
}
