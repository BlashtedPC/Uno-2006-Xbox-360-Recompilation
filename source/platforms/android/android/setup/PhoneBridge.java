package com.blashted.unorecomp.setup;

import java.io.IOException;
import java.io.OutputStream;
import java.net.Proxy;
import java.net.URL;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLContext;
import javax.net.ssl.TrustManager;
import javax.net.ssl.X509TrustManager;

final class PhoneBridge {
    private static final long MAX_APK=512L*1024*1024;
    private static final String MIME="application/vnd.android.package-archive";
    private static final Pattern PAIR=Pattern.compile("UNO1:([0-9]{1,5}):([0-9a-f]{64}):([0-9a-f]{64})");

    static final class Pairing {
        final int port;
        final byte[] pin;
        final String token;
        private Pairing(int port,byte[] pin,String token) {
            this.port=port; this.pin=pin; this.token=token;
        }
    }

    static Pairing parse(String text) {
        Matcher match=PAIR.matcher(text.trim());
        if (!match.matches()) throw new IllegalArgumentException("Paste the pairing code from the phone builder.");
        int port=Integer.parseInt(match.group(1));
        if (port<1024 || port>65535) throw new IllegalArgumentException("This pairing code has an invalid port.");
        String hex=match.group(2);
        byte[] raw=new byte[32];
        for (int i=0;i<raw.length;i++) raw[i]=(byte)Integer.parseInt(hex.substring(2*i,2*i+2),16);
        return new Pairing(port,raw,match.group(3));
    }

    private static SSLContext pinned(byte[] pin) throws GeneralSecurityException {
        X509TrustManager tm=new X509TrustManager() {
            @Override public void checkClientTrusted(X509Certificate[] certs,String auth) throws CertificateException {
                throw new CertificateException("No client certificates");
            }
            @Override public void checkServerTrusted(X509Certificate[] certs,String auth) throws CertificateException {
                if (certs==null || certs.length==0) throw new CertificateException("Missing builder certificate");
                try {
                    certs[0].checkValidity();
                    byte[] actual=MessageDigest.getInstance("SHA-256").digest(certs[0].getEncoded());
                    if (!MessageDigest.isEqual(pin,actual)) throw new CertificateException("Builder pairing did not match");
                } catch (GeneralSecurityException e) {
                    throw new CertificateException("Builder pairing did not match",e);
                }
            }
            @Override public X509Certificate[] getAcceptedIssuers() { return new X509Certificate[0]; }
        };
        SSLContext ssl=SSLContext.getInstance("TLS");
        ssl.init(null,new TrustManager[]{tm},null);
        return ssl;
    }

    static void build(Pairing pair,Path game,Path update,Path apk) throws IOException {
        long a=Files.size(game),b=Files.size(update);
        if (a<1 || a>SetupFiles.MAX_GAME || b<1 || b>SetupFiles.MAX_UPDATE)
            throw new IOException("One of the selected files has an invalid size.");
        HttpsURLConnection conn=(HttpsURLConnection)new URL("https://127.0.0.1:"+pair.port+"/v1/build")
            .openConnection(Proxy.NO_PROXY);
        try {
            conn.setSSLSocketFactory(pinned(pair.pin).getSocketFactory());
            conn.setConnectTimeout(5000);
            conn.setReadTimeout(3660000);
            conn.setInstanceFollowRedirects(false);
            conn.setUseCaches(false);
            conn.setRequestMethod("POST");
            conn.setDoOutput(true);
            conn.setFixedLengthStreamingMode(a+b);
            conn.setRequestProperty("Content-Type","application/octet-stream");
            conn.setRequestProperty("Authorization","Bearer "+pair.token);
            conn.setRequestProperty("X-UNO-Game-Length",Long.toString(a));
            conn.setRequestProperty("X-UNO-Update-Length",Long.toString(b));
            try (OutputStream body=conn.getOutputStream()) {
                Files.copy(game,body); Files.copy(update,body);
            }
            int response=conn.getResponseCode();
            if (response!=200) throw new IOException(response==401 || response==404 ?
                "This pairing code no longer matches the phone builder." :
                "The phone builder could not finish. Check its terminal for the error.");
            long size=conn.getContentLengthLong();
            if (!MIME.equals(conn.getContentType()) || size<1 || size>MAX_APK)
                throw new IOException("The phone builder did not return a valid APK.");
            SetupFiles.copy(conn.getInputStream(),apk,size);
            if (Files.size(apk)!=size) {
                Files.deleteIfExists(apk);
                throw new IOException("The APK transfer was incomplete.");
            }
        } catch (GeneralSecurityException | javax.net.ssl.SSLHandshakeException e) {
            throw new IOException("The phone builder did not match the pairing code.",e);
        } catch (java.net.ConnectException e) {
            throw new IOException("Start the phone builder and paste its current pairing code.",e);
        } finally {
            conn.disconnect();
        }
    }
}

