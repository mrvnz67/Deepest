package com.deepest.app;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.Authenticator;
import java.net.HttpURLConnection;
import java.net.InetSocketAddress;
import java.net.PasswordAuthentication;
import java.net.Proxy;
import java.net.URL;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

public final class HttpBridge {
    private HttpBridge() {}

    private static final Map<String, String[]> PROXY_AUTH = new ConcurrentHashMap<>();
    private static boolean authInstalled = false;

    private static synchronized void rememberProxyAuth(String key, String user, String pass) {
        PROXY_AUTH.put(key, new String[]{user, pass});
        if (authInstalled) return;
        try {
            Authenticator.setDefault(new Authenticator() {
                @Override protected PasswordAuthentication getPasswordAuthentication() {
                    String proto = getRequestingProtocol();
                    boolean socks = proto != null && proto.toUpperCase(Locale.US).contains("SOCKS");
                    if (getRequestorType() != Authenticator.RequestorType.PROXY && !socks) return null;
                    String host = getRequestingHost();
                    String key = (host == null ? "" : host.toLowerCase(Locale.US)) + ":" + getRequestingPort();
                    String[] creds = PROXY_AUTH.get(key);
                    if (creds == null) return null;
                    return new PasswordAuthentication(creds[0], creds[1].toCharArray());
                }
            });
            authInstalled = true;
        } catch (Throwable ignored) {
        }
    }

    private static Proxy parseProxy(String rawProxy) {
        String raw = rawProxy == null ? "" : rawProxy.trim();
        if (raw.isEmpty()) return null;
        boolean socks = raw.startsWith("socks");
        String p = raw;
        int scheme = p.indexOf("://");
        if (scheme >= 0) p = p.substring(scheme + 3);
        String[] seg = p.split(":", -1);
        String host = seg.length > 0 ? seg[0].trim() : "";
        if (host.isEmpty()) return null;
        int port = socks ? 1080 : 8080;
        if (seg.length > 1) {
            try {
                port = Integer.parseInt(seg[1].trim());
            } catch (Exception ignored) {
            }
        }
        if (!socks && scheme < 0 && (port == 1080 || port == 1081 || port == 9050)) socks = true;
        String user = seg.length > 2 ? seg[2].trim() : "";
        String pass = seg.length > 3 ? seg[3].trim() : "";
        String key = host.toLowerCase(Locale.US) + ":" + port;
        if (!user.isEmpty() || !pass.isEmpty()) rememberProxyAuth(key, user, pass);
        return new Proxy(socks ? Proxy.Type.SOCKS : Proxy.Type.HTTP, new InetSocketAddress(host, port));
    }

    public static String request(String method, String url, String headers, String body, String proxy) {
        int status = 0;
        String error = "";
        List<String[]> respHeaders = new java.util.ArrayList<>();
        String respBody = "";
        HttpURLConnection conn = null;
        try {
            URL u = new URL(url);
            Proxy pr = parseProxy(proxy);
            conn = pr != null ? (HttpURLConnection) u.openConnection(pr)
                    : (HttpURLConnection) u.openConnection();
            conn.setInstanceFollowRedirects(false);
            conn.setConnectTimeout(15000);
            conn.setReadTimeout(20000);
            conn.setRequestMethod(method == null || method.isEmpty() ? "GET" : method.toUpperCase(Locale.US));
            conn.setUseCaches(false);
            if (headers != null) {
                for (String line : headers.split("\n")) {
                    int tab = line.indexOf('\t');
                    if (tab > 0) conn.setRequestProperty(line.substring(0, tab), line.substring(tab + 1));
                }
            }
            boolean isPost = "POST".equalsIgnoreCase(conn.getRequestMethod());
            if (isPost) {
                byte[] bodyBytes = (body != null ? body : "").getBytes("UTF-8");
                conn.setDoOutput(true);
                if (conn.getRequestProperty("Content-Type") == null) {
                    conn.setRequestProperty("Content-Type", "application/x-www-form-urlencoded");
                }
                conn.setFixedLengthStreamingMode(bodyBytes.length);
                OutputStream os = conn.getOutputStream();
                os.write(bodyBytes);
                os.flush();
                os.close();
            }
            status = conn.getResponseCode();
            Map<String, List<String>> hf = conn.getHeaderFields();
            if (hf != null) {
                for (Map.Entry<String, List<String>> e : hf.entrySet()) {
                    if (e.getKey() == null) continue;
                    List<String> vals = e.getValue();
                    if (vals == null) continue;
                    for (String v : vals) {
                        if (v != null) respHeaders.add(new String[]{e.getKey(), v});
                    }
                }
            }
            InputStream is;
            try {
                is = conn.getInputStream();
            } catch (Exception ex) {
                is = conn.getErrorStream();
            }
            if (is != null) {
                ByteArrayOutputStream bos = new ByteArrayOutputStream();
                byte[] buf = new byte[8192];
                int n;
                while ((n = is.read(buf)) > 0) bos.write(buf, 0, n);
                is.close();
                respBody = new String(bos.toByteArray(), "UTF-8");
            }
        } catch (Exception e) {
            status = 0;
            error = e.getClass().getSimpleName() + ": " + e.getMessage();
            if (error == null) error = "request failed";
        } finally {
            if (conn != null) conn.disconnect();
        }
        error = error.replace("\r", " ").replace("\n", " ").replace("\t", " ");
        StringBuilder out = new StringBuilder();
        out.append(status).append('\n').append(error).append('\n');
        for (String[] e : respHeaders) {
            String v = e[1];
            if (v == null) continue;
            v = v.replace("\r", " ").replace("\n", " ").replace("\t", " ");
            out.append(e[0]).append('\t').append(v).append('\n');
        }
        out.append('\n');
        if (status > 0) out.append(respBody);
        return out.toString();
    }
}
