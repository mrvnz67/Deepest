package com.deepest.app;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.InetSocketAddress;
import java.net.Proxy;
import java.net.URL;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

public final class HttpBridge {
    private HttpBridge() {}

    public static String request(String method, String url, String headers, String body, String proxy) {
        int status = 0;
        String error = "";
        List<String[]> respHeaders = new java.util.ArrayList<>();
        String respBody = "";
        HttpURLConnection conn = null;
        try {
            URL u = new URL(url);
            if (proxy != null && !proxy.trim().isEmpty()) {
                String p = proxy.trim();
                if (p.startsWith("http://")) p = p.substring(7);
                if (p.startsWith("socks")) p = p.substring(p.indexOf("://") + 3);
                int c = p.indexOf(':');
                String host = c > 0 ? p.substring(0, c) : p;
                int port = 8080;
                if (c > 0) {
                    String ps = p.substring(c + 1);
                    int c2 = ps.indexOf(':');
                    if (c2 >= 0) ps = ps.substring(0, c2);
                    try {
                        port = Integer.parseInt(ps.trim());
                    } catch (Exception ignored) {
                        port = 8080;
                    }
                }
                Proxy pr = new Proxy(Proxy.Type.HTTP, new InetSocketAddress(host.trim(), port));
                conn = (HttpURLConnection) u.openConnection(pr);
            } else {
                conn = (HttpURLConnection) u.openConnection();
            }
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
