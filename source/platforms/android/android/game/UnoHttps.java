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
            URL url = new URL(address);
            if (!validHttps(url)) return status(-1);
            final boolean picture = "GET".equals(method) && payload.length==0 &&
                url.getPath().matches("/api/gamerpics/[0-9]+") && url.getQuery()==null;
            final long deadline = System.nanoTime() + Math.max(100,Math.min(60_000,timeoutMs)) * 1_000_000L;
            String auth=token;
            for(int hop=0;hop<=3;hop++) {
            final long remaining=(deadline-System.nanoTime())/1_000_000L;
            if(remaining<1)return status(-1);
            final int timeout=(int)Math.min(60_000,remaining);
            conn = connector.open(url);
            conn.setConnectTimeout(timeout);
            conn.setReadTimeout(timeout);
            // Never follow redirects that could pass a session token/body to another origin.
            conn.setInstanceFollowRedirects(false);
            conn.setUseCaches(false);
            conn.setRequestMethod(method);
            conn.setRequestProperty("User-Agent","RexglueGuide/1.0");
            if (!auth.isEmpty()) conn.setRequestProperty("Authorization","Bearer "+auth);
            if (!type.isEmpty()) conn.setRequestProperty("Content-Type",type);
            if (payload.length != 0 || "POST".equals(method) || "PUT".equals(method)) {
                if ("GET".equals(method) || "HEAD".equals(method)) return status(-1);
                conn.setDoOutput(true);
                conn.setFixedLengthStreamingMode(payload.length);
                try (OutputStream stream=conn.getOutputStream()) { stream.write(payload); }
            }
            final int code=conn.getResponseCode();
            if (code < 100 || code > 599 || remainingMillis(deadline)==0) return status(-1);
            final ByteArrayOutputStream result = new ByteArrayOutputStream();
            result.write(status(code));
            if (code >= 300 && code < 400) {
                if(!picture || hop==3 || !(code==301||code==302||code==303||code==307||code==308))return result.toByteArray();
                final String location=conn.getHeaderField("Location");
                if(location==null||location.isEmpty()||location.length()>8192)return result.toByteArray();
                final URL next = new URL(url,location);
                if(!validHttps(next))return result.toByteArray();
                final boolean same=origin(url,next);
                // Verified title archive CDN and the established account host are the only
                // cross-origin targets allowed. Never forward the session bearer to them.
                final boolean approved=same || (next.getPort()==-1||next.getPort()==443) &&
                    (next.getHost().equalsIgnoreCase("assets.xboxgamer.pics") ||
                     next.getHost().equalsIgnoreCase("rexliveless.xyz") ||
                     next.getHost().toLowerCase(java.util.Locale.ROOT).endsWith(".rexliveless.xyz"));
                android.util.Log.i("UNO","Gamerpic HTTPS redirect: host="+next.getHost()+" allowed="+approved+" same="+same);
                if(!approved)return result.toByteArray();
                if(!same)auth="";
                conn.disconnect();conn=null;url=next;continue;
            }
            int bodyTimeout=remainingMillis(deadline);
            if (bodyTimeout==0) return status(-1);
            conn.setReadTimeout(bodyTimeout);
            try (InputStream stream = code >= 400 ? conn.getErrorStream() : conn.getInputStream()) {
                if (stream != null) {
                    final byte[] buf = new byte[8192];
                    for (;;) {
                        final int readTimeout=remainingMillis(deadline);
                        if (readTimeout==0) return status(-1);
                        conn.setReadTimeout(readTimeout);
                        final int n=stream.read(buf);
                        // EOF/empty responses must meet the same absolute deadline as data.
                        if (remainingMillis(deadline)==0) return status(-1);
                        if (n==-1) break;
                        if (result.size() + n > LIMIT) return status(-1);
                        result.write(buf,0,n);
                    }
                }
            }
            return remainingMillis(deadline)==0 ? status(-1) : result.toByteArray();
            }
            return status(-1);
        } catch (UnknownHostException e) { return status(-2); }
          catch (SSLHandshakeException | SSLPeerUnverifiedException e) { return status(-3); }
          catch (IOException | IllegalArgumentException | SecurityException e) { return status(-1); }
        finally { if (conn != null) conn.disconnect(); }
    }

    private static int remainingMillis(long deadline) {
        final long remaining=(deadline-System.nanoTime())/1_000_000L;
        return remaining<1?0:(int)Math.min(60_000L,remaining);
    }

    private static boolean validHttps(URL u) {
        return "https".equalsIgnoreCase(u.getProtocol())&&!u.getHost().isEmpty()&&u.getUserInfo()==null&&u.getRef()==null;
    }
    private static boolean origin(URL a,URL b) {
        return a.getHost().equalsIgnoreCase(b.getHost()) &&
            (a.getPort()==-1?443:a.getPort())==(b.getPort()==-1?443:b.getPort());
    }
    private static boolean headerValue(String value,int maxLength) {
        return value != null && value.length() <= maxLength &&
            value.chars().allMatch(c -> c >= 32 && c <= 126);
    }

    private static byte[] status(int code) { return ByteBuffer.allocate(4).putInt(code).array(); }
}

