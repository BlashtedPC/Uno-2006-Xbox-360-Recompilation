package com.blashted.unorecomp.setup;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import java.nio.file.Path;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.spec.ECGenParameterSpec;
import javax.security.auth.x500.X500Principal;

/** Private prototype, not used by the QA worker. Keep Setup installed to retain this identity. */
final class LocalApkIdentity {
    private static final String PROVIDER = "AndroidKeyStore";
    private static final String ALIAS = "uno-personal-install-v1";
    private LocalApkIdentity() {}

    static synchronized byte[] currentCertificate() throws Exception {
        KeyStore store = KeyStore.getInstance(PROVIDER);
        store.load(null);
        java.security.cert.Certificate certificate = store.getCertificate(ALIAS);
        return certificate == null ? null : certificate.getEncoded();
    }

    static synchronized void sign(Path privateJob) throws Exception {
        KeyStore store = KeyStore.getInstance(PROVIDER);
        store.load(null);
        if (!store.containsAlias(ALIAS)) {
            KeyPairGenerator generator = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC, PROVIDER);
            generator.initialize(new KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_SIGN)
                .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
                .setCertificateSubject(new X500Principal("CN=UNO Personal Install"))
                .setDigests(KeyProperties.DIGEST_SHA256)
                .build());
            generator.generateKeyPair();
        }
        if (!(store.getEntry(ALIAS, null) instanceof KeyStore.PrivateKeyEntry))
            throw new java.security.KeyStoreException("UNO's existing signing identity could not be opened.");
        KeyStore.PrivateKeyEntry identity = (KeyStore.PrivateKeyEntry) store.getEntry(ALIAS, null);
        LocalApkSigning.sign(privateJob, identity.getPrivateKey(),
            (java.security.cert.X509Certificate) identity.getCertificate());
    }
}
