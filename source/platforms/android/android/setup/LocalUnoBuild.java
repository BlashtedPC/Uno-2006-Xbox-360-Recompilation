package com.blashted.unorecomp.setup;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.util.function.Consumer;

/** Native build coordinator. Not connected to the QA Build button or public packaging yet. */
final class LocalUnoBuild {
    private LocalUnoBuild() {}

    interface VerifiedToolset {
        // The implementation must authenticate the pinned, non-executable assets before creating these roots.
        Path stagePortTemplate(Path ownedJob) throws Exception;
        Path prepareBuildHome(Path job) throws Exception;
        Path runtimeSourceRoot();
        Path sysroot();
        Path resourceDirectory();
        Path neutralShell();
        byte[] readPinnedCompilePlan() throws Exception;
        Path collectLibraries(Path generatedGame,Path job) throws Exception;
    }

    static Path run(android.content.Context context,Path job,VerifiedToolset tools, String pinnedShell, SetupStorageMeter meter,Consumer<String> report,java.util.function.IntConsumer percent) throws Exception {
        Path canonical=job.toRealPath();
        LocalUnoPackage.verifyShell(tools.neutralShell(),pinnedShell);
        stage(report,meter,"Verifying and extracting the UNO game and Title Update 5.");
        Path owned=LocalUnoInputs.prepare(canonical);
        stage(report,meter,"Preparing the Android build dependencies.");
        Path port=tools.stagePortTemplate(owned);
        if (!port.equals(owned.resolve("port")) || !port.toRealPath().equals(port)) throw new IOException("Invalid internal UNO port files.");
        Path build=tools.prepareBuildHome(canonical);
        if (!build.startsWith(canonical) || build.equals(canonical) || !build.toRealPath().equals(build))
            throw new IOException("Invalid internal build folder.");
        stage(report,meter,"Translating UNO. Keep Setup open.");
        LocalUnoCodegen.generate(context,owned);
        stage(report,meter,"Compiling UNO on this device. This may take a couple minutes.");
        Path game=LocalUnoCompiler.build(context,tools.readPinnedCompilePlan(),port,tools.runtimeSourceRoot(),
            build,tools.sysroot(),tools.resourceDirectory(),(done,total)->{
                percent.accept(done*100/total);
                report.accept("Compiling UNO: "+done+" of "+total+" files.");
            },()->{
                percent.accept(100);
                stage(report,meter,"Reusing the 65 verified local game files and linking UNO.");
            });
        stage(report,meter,"Preparing the personal APK.");
        Path libs=tools.collectLibraries(game,canonical);
        if (!libs.startsWith(canonical) || !Files.isDirectory(libs,LinkOption.NOFOLLOW_LINKS) ||
            !libs.toRealPath().equals(libs)) throw new IOException("Invalid APK library staging folder.");
        LocalUnoPackage.assemble(canonical,tools.neutralShell(),owned,libs,pinnedShell);
        stage(report,meter,"Signing your personal APK.");
        LocalApkIdentity.sign(canonical);
        meter.sample();
        return canonical.resolve("UNO.apk");
    }

    private static void stage(Consumer<String> report,SetupStorageMeter meter,String message) {
        meter.sample();
        report.accept(message);
    }
}
