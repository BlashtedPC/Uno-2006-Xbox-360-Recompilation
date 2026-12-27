package com.blashted.unorecomp.setup;

import com.android.apksig.ApkSigner;
import com.android.apksig.ApkVerifier;
import com.android.apksig.DefaultApkSignerEngine;
import com.android.apksig.util.RunnablesExecutor;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.security.PrivateKey;
import java.security.cert.X509Certificate;
import java.util.Collections;

/** Private local-builder prototype. Sign only the APK assembled by this app in its own job. */
final class LocalApkSigning {
    private LocalApkSigning() {}

    static void sign(Path job, PrivateKey key, X509Certificate cert) throws Exception {
        if (key == null || cert == null ||
            !Files.isDirectory(job, LinkOption.NOFOLLOW_LINKS) || !job.toRealPath().equals(job))
            throw new IOException("Invalid local signing job or identity.");
        Path input = job.resolve("UNO-unsigned.apk");
        Path result = job.resolve("UNO.apk");
        if (!Files.isRegularFile(input, LinkOption.NOFOLLOW_LINKS) ||
            Files.exists(result, LinkOption.NOFOLLOW_LINKS))
            throw new IOException("Expected a fresh UNO signing job.");
        SetupFiles.checkApk(input);
        Path temporary = Files.createTempFile(job, ".uno-signing-", ".apk");
        try {
            // The upstream default can fan out to 32 workers. A direct-buffer
            // allocation failure in a worker may not return to this caller.
            // Signing is a short phase; keep it serial and propagate failures.
            var config = new DefaultApkSignerEngine.SignerConfig.Builder(
                    "UNO", key, Collections.singletonList(cert)).build();
            var engine = new DefaultApkSignerEngine.Builder(Collections.singletonList(config),29)
                .setV1SigningEnabled(false).setV2SigningEnabled(true).setV3SigningEnabled(true).build();
            engine.setExecutor(RunnablesExecutor.SINGLE_THREADED);
            try {
                // With an explicit engine, scheme flags are configured on the
                // engine; APK v4 defaults to disabled. Preserve page alignment.
                new ApkSigner.Builder(engine).setInputApk(input.toFile())
                    .setOutputApk(temporary.toFile()).setAlignmentPreserved(true)
                    .setLibraryPageAlignmentBytes(16384).build().sign();
            } finally { engine.close(); }
            SetupFiles.checkApk(temporary);
            ApkVerifier.Result verified = new ApkVerifier.Builder(temporary.toFile())
                .setMinCheckedPlatformVersion(29).build().verify();
            if (!verified.isVerified() ||
                (!verified.isVerifiedUsingV2Scheme() && !verified.isVerifiedUsingV3Scheme()) ||
                verified.getSignerCertificates().size() != 1 ||
                !MessageDigest.isEqual(cert.getEncoded(), verified.getSignerCertificates().get(0).getEncoded()))
                throw new IOException("The APK could not be verified with this installation's signing identity.");
            // The job lives in a fresh private directory and has one build
            // writer. Android's app sandbox can reject hard-link creation.
            if (Files.exists(result, LinkOption.NOFOLLOW_LINKS))
                throw new IOException("The local APK already exists.");
            Files.move(temporary, result, java.nio.file.StandardCopyOption.ATOMIC_MOVE);
        } catch (OutOfMemoryError exhausted) {
            throw new IOException("Not enough memory to sign UNO locally. Close other apps and try setup again.", exhausted);
        } finally {
            Files.deleteIfExists(temporary);
        }
    }
}
