package com.blashted.unorecomp.setup;

import com.android.apksig.ApkSigner;
import com.android.apksig.ApkVerifier;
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
            var config = new ApkSigner.SignerConfig.Builder(
                    "UNO", key, Collections.singletonList(cert)).build();
            new ApkSigner.Builder(Collections.singletonList(config))
                .setInputApk(input.toFile()).setOutputApk(temporary.toFile())
                .setMinSdkVersion(29).setV1SigningEnabled(false).setV2SigningEnabled(true)
                .setV3SigningEnabled(true).setV4SigningEnabled(false).setAlignmentPreserved(true)
                .setLibraryPageAlignmentBytes(16384).build().sign();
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
        } finally {
            Files.deleteIfExists(temporary);
        }
    }
}
