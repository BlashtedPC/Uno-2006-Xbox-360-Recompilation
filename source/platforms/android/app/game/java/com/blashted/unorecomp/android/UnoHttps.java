package com.blashted.unorecomp.android;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.UnknownHostException;
import java.net.URL;
import java.nio.ByteBuffer;
import java.util.Set;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLHandshakeException;
import javax.net.ssl.SSLPeerUnverifiedException;

// Native Guide wire format: signed big-endian HTTP status, then raw body bytes.
// Keep TLS certificate/hostname checks at their platform defaults.
final class UnoHttps {
    private static final int LIMIT = 16 * 1024 * 1024;
    private static final Set<String> METHODS =
        Set.of("GET", "HEAD", "POST", "PUT", "DELETE", "PATCH", "OPTIONS");
    interface Connector { HttpsURLConnection open(URL url) throws IOException; }

    static byte[] request(String method, String address, String token, String type,
                          byte[] payload, int timeoutMs) {
        return request(method,address,token,type,payload,timeoutMs,
            url -> (HttpsURLConnection)url.openConnection());
    }

    static byte[] request(String method, String address, String token, String type,
                          byte[] payload, int timeoutMs, Connector connector) {
        HttpsURLConnection conn = null;
        try {
            if (method == null || !METHODS.contains(method) || address == null ||
                !headerValue(token,8192) || !headerValue(type,256) || payload == null ||
                payload.length > LIMIT) return status(-1);
            final URL url = new URL(address);
            if (!"https".equalsIgnoreCase(url.getProtocol()) || url.getHost().isEmpty() ||
                url.getUserInfo() != null || url.getRef() != null) return status(-1);
            final int timeout = Math.max(100,Math.min(60_000,timeoutMs));
            final long deadline = System.nanoTime() + timeout * 1_000_000L;
            conn = connector.open(url);
            conn.setConnectTimeout(timeout);
            conn.setReadTimeout(timeout);
            // Never follow redirects that could pass a session token/body to another origin.
            conn.setInstanceFollowRedirects(false);
            conn.setUseCaches(false);
            conn.setRequestMethod(method);
            conn.setRequestProperty("User-Agent","RexglueGuide/1.0");
            if (!token.isEmpty()) conn.setRequestProperty("Authorization","Bearer "+token);
            if (!type.isEmpty()) conn.setRequestProperty("Content-Type",type);
            if (payload.length != 0 || "POST".equals(method) || "PUT".equals(method)) {
                if ("GET".equals(method) || "HEAD".equals(method)) return status(-1);
                conn.setDoOutput(true);
                conn.setFixedLengthStreamingMode(payload.length);
                try (OutputStream stream=conn.getOutputStream()) { stream.write(payload); }
            }
            final int code=conn.getResponseCode();
            if (code < 100 || code > 599) return status(-1);
            final ByteArrayOutputStream result = new ByteArrayOutputStream();
            result.write(status(code));
            if (code >= 300 && code < 400) return result.toByteArray();
            try (InputStream stream = code >= 400 ? conn.getErrorStream() : conn.getInputStream()) {
                if (stream != null) {
                    final byte[] buf = new byte[8192];
                    for (int n; (n=stream.read(buf)) != -1;) {
                        if (result.size() + n > LIMIT || System.nanoTime() > deadline)
                            return status(-1);
                        result.write(buf,0,n);
                    }
                }
            }
            return result.toByteArray();
        } catch (UnknownHostException e) { return status(-2); }
          catch (SSLHandshakeException | SSLPeerUnverifiedException e) { return status(-3); }
          catch (IOException | IllegalArgumentException | SecurityException e) { return status(-1); }
        finally { if (conn != null) conn.disconnect(); }
    }

    private static boolean headerValue(String value,int maxLength) {
        return value != null && value.length() <= maxLength &&
            value.chars().allMatch(c -> c >= 32 && c <= 126);
    }

    private static byte[] status(int code) { return ByteBuffer.allocate(4).putInt(code).array(); }
}

