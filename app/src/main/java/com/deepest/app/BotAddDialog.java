package com.deepest.app;

import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.text.InputType;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONObject;

import java.util.Random;

public class BotAddDialog {
    private static final String HEX = "0123456789ABCDEF";
    private static final String BASE32 = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

    private final MainActivity act;
    private final Runnable afterChange;
    private final Random rng = new Random();

    private AlertDialog dialog;
    private EditText idName, ident, pass, mac, rid, wk, hash, platform, otp, proxy;
    private TextView message;
    private boolean messageError = false;

    public static void show(MainActivity act, Runnable afterChange) {
        new BotAddDialog(act, afterChange).open();
    }

    private BotAddDialog(MainActivity act, Runnable afterChange) {
        this.act = act;
        this.afterChange = afterChange;
    }

    private void open() {
        LinearLayout content = Ui.col(act);
        content.setPadding(Ui.dp(14), Ui.dp(2), Ui.dp(14), Ui.dp(10));

        message = Ui.text(act, "", 11.5f, Ui.SUCCESS, false);
        message.setPadding(0, Ui.dp(1), 0, Ui.dp(4));
        content.addView(message, Ui.matchWidth());

        idName = Ui.input(act, "Enter ID / Email [Optional]");
        ident = Ui.input(act, "Enter GrowID / Mail / LToken / Token");
        pass = Ui.input(act, "Enter Password");
        pass.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
        mac = Ui.input(act, "Enter MAC [Optional]");
        rid = Ui.input(act, "Enter RID [Optional]");
        wk = Ui.input(act, "Enter WK [Optional]");
        hash = Ui.input(act, "Enter Hash [Optional]");
        platform = Ui.input(act, "Enter Platform [Optional]");
        otp = Ui.input(act, "Enter OTP Secret [Optional]");
        proxy = Ui.input(act, "Enter Custom Proxy [Optional]");
        String autoProxy = ProxyScreen.pickAvailableProxy(act);
        if (!autoProxy.isEmpty()) proxy.setText(autoProxy);

        addField(content, ident);
        addField(content, idName);
        addField(content, pass);
        addField(content, mac);
        addField(content, rid);
        addField(content, wk);
        addField(content, hash);
        addField(content, platform);
        addField(content, otp);
        addField(content, proxy);

        TextView addBtn = Ui.button(act, "Add bot", true, false);
        addBtn.setOnClickListener(v -> submit());
        content.addView(addBtn, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Ui.dp(30)));
        content.addView(spaceY(6));

        LinearLayout row1 = Ui.row(act);
        TextView paste = Ui.button(act, "Paste clipboard", false, false);
        paste.setOnClickListener(v -> {
            String clip = readClipboard();
            if (clip.isEmpty()) return;
            String extracted = MainActivity.extractGoogleToken(clip);
            if (!extracted.isEmpty()) {
                ident.setText(extracted);
                setMessage("Google token extracted from clipboard.", false);
            } else {
                ident.setText(clip);
            }
        });
        row1.addView(paste, Ui.lp(0, Ui.dp(30), 1f));
        TextView openLogin = Ui.button(act, "Google login", false, false);
        LinearLayout.LayoutParams olp = Ui.lp(0, Ui.dp(30), 1f);
        olp.leftMargin = Ui.dp(8);
        openLogin.setOnClickListener(v -> {
            setMessage("Preparing Google login...", false);
            act.startGoogleLogin(new MainActivity.GoogleLoginCallback() {
                @Override public void onToken(String tokenValue) {
                    if (ident != null) ident.setText(tokenValue);
                    setMessage("Google token captured. Click Add bot.", false);
                }
                @Override public void onMessage(String msg, boolean error) {
                    setMessage(msg, error);
                }
            });
        });
        row1.addView(openLogin, olp);
        content.addView(row1, Ui.matchWidth());
        content.addView(spaceY(6));

        LinearLayout bottom = Ui.row(act);
        TextView loadBtn = Ui.button(act, "Load bot", false, false);
        loadBtn.setOnClickListener(v -> loadBots());
        bottom.addView(loadBtn, Ui.lp(0, Ui.dp(30), 1f));
        TextView closeBtn = Ui.button(act, "Close", false, false);
        LinearLayout.LayoutParams clp = Ui.lp(0, Ui.dp(30), 1f);
        clp.leftMargin = Ui.dp(8);
        closeBtn.setOnClickListener(v -> {
            if (dialog != null) dialog.dismiss();
        });
        bottom.addView(closeBtn, clp);
        content.addView(bottom, Ui.matchWidth());

        ScrollView sv = Ui.scroll(act, content);
        dialog = act.showDialog("Add bot", sv);
        if (dialog.getWindow() != null) {
            int wpx = Math.min(Ui.dp(320), (int) (act.getResources().getDisplayMetrics().widthPixels * 0.70f));
            dialog.getWindow().setLayout(wpx, ViewGroup.LayoutParams.WRAP_CONTENT);
        }
        dialog.setOnDismissListener(d -> act.cancelGoogleLogin());
    }

    private void addField(LinearLayout parent, EditText field) {
        field.setMinHeight(Ui.dp(28));
        field.setPadding(Ui.dp(8), Ui.dp(4), Ui.dp(8), Ui.dp(4));
        parent.addView(field, Ui.matchWidth());
        parent.addView(spaceY(4));
    }

    private View spaceY(int dp) {
        View v = new View(act);
        v.setLayoutParams(new LinearLayout.LayoutParams(1, Ui.dp(dp)));
        return v;
    }

    private String readClipboard() {
        try {
            ClipboardManager cm = (ClipboardManager) act.getSystemService(Context.CLIPBOARD_SERVICE);
            if (cm == null) return "";
            ClipData clip = cm.getPrimaryClip();
            if (clip == null || clip.getItemCount() == 0) return "";
            CharSequence cs = clip.getItemAt(0).coerceToText(act);
            return cs == null ? "" : cs.toString().trim();
        } catch (Exception e) {
            return "";
        }
    }

    private String fieldText(EditText e) {
        return e == null ? "" : e.getText().toString().trim();
    }

    private void setMessage(String msg, boolean error) {
        messageError = error;
        if (message != null) {
            message.setText(msg);
            message.setTextColor(error ? Ui.DANGER : Ui.SUCCESS);
        }
    }

    private void finishAdd(String toastText) {
        act.reload();
        if (afterChange != null) afterChange.run();
        if (dialog != null) dialog.dismiss();
        act.toast(toastText);
    }

    private String randomHex(int len) {
        StringBuilder sb = new StringBuilder(len);
        for (int i = 0; i < len; ++i) sb.append(HEX.charAt(rng.nextInt(16)));
        return sb.toString();
    }

    private String randomDigits(int len) {
        StringBuilder sb = new StringBuilder(len);
        for (int i = 0; i < len; ++i) sb.append((char) ('0' + rng.nextInt(10)));
        return sb.toString();
    }

    private String randomMac() {
        StringBuilder sb = new StringBuilder(17);
        for (int i = 0; i < 6; ++i) {
            if (i > 0) sb.append(':');
            sb.append(HEX.charAt(rng.nextInt(16)));
            sb.append(HEX.charAt(rng.nextInt(16)));
        }
        return sb.toString();
    }

    private String randomBase32(int len) {
        StringBuilder sb = new StringBuilder(len);
        for (int i = 0; i < len; ++i) sb.append(BASE32.charAt(rng.nextInt(BASE32.length())));
        return sb.toString();
    }

    private static boolean isHex(String s) {
        if (s.isEmpty()) return false;
        for (int i = 0; i < s.length(); ++i) {
            if (Character.digit(s.charAt(i), 16) < 0) return false;
        }
        return true;
    }

    private static String[] parseColonRecord(String line) {
        int colon = line.indexOf(':');
        int bar = line.indexOf('|');
        int cut = colon < 0 ? bar : (bar < 0 ? colon : Math.min(colon, bar));
        if (cut <= 0 || cut + 1 >= line.length()) return null;
        String email = line.substring(0, cut);
        String[] seg = line.substring(cut + 1).split(":", -1);
        if (seg.length < 9) return null;
        String platform = "0";
        int n = seg.length;
        if (n >= 10) {
            String last = seg[n - 1];
            if (!last.equals("0") && !last.equals("2")) return null;
            platform = last;
            --n;
        }
        StringBuilder mac = new StringBuilder();
        for (int i = 0; i < 6; ++i) {
            if (seg[i].length() != 2 || !isHex(seg[i])) return null;
            if (i > 0) mac.append(':');
            mac.append(seg[i]);
        }
        StringBuilder token = new StringBuilder(seg[8]);
        for (int i = 9; i < n; ++i) token.append(':').append(seg[i]);
        return new String[]{email, mac.toString(), seg[6], seg[7], token.toString(), platform};
    }

    private void submit() {
        setMessage("", false);
        String identValue = fieldText(ident);
        String passValue = fieldText(pass);
        if (identValue.isEmpty()) {
            setMessage("GrowID / Mail / LToken / Token is required.", true);
            return;
        }
        String idValue = fieldText(idName);
        String macValue = fieldText(mac);
        String ridValue = fieldText(rid);
        String wkValue = fieldText(wk);
        String hashValue = fieldText(hash);
        String platformValue = fieldText(platform);
        String otpValue = fieldText(otp);
        String proxyValue = fieldText(proxy);
        if (proxyValue.isEmpty()) proxyValue = ProxyScreen.pickAvailableProxy(act);
        if (otpValue.isEmpty()) otpValue = randomBase32(16);

        int idx = -1;
        String doneText = "";
        boolean custom = false;
        if (MainActivity.looksLikeGoogleJson(identValue)) {
            String tokenValue = MainActivity.extractGoogleToken(identValue);
            if (tokenValue.isEmpty()) {
                setMessage("Invalid Google token JSON.", true);
                return;
            }
            if (!NativeBridge.validateToken(tokenValue)) {
                setMessage("Invalid token record.", true);
                return;
            }
            idx = NativeBridge.addBot("", tokenValue);
            doneText = "Google bot added";
        } else if (identValue.contains("|")) {
            if (NativeBridge.validateToken(identValue)) {
                idx = NativeBridge.addBot("", identValue);
                doneText = "Token bot added";
            } else {
                String[] rec = parseColonRecord(identValue);
                if (rec == null) {
                    setMessage("Invalid token record.", true);
                    return;
                }
                if (idValue.isEmpty()) idValue = rec[0];
                if (macValue.isEmpty()) macValue = rec[1];
                if (ridValue.isEmpty()) ridValue = rec[2];
                if (wkValue.isEmpty()) wkValue = rec[3];
                identValue = rec[4];
                if (platformValue.isEmpty()) platformValue = rec[5];
                custom = true;
            }
        } else if (!passValue.isEmpty()) {
            idx = NativeBridge.addGrowIdBot("", identValue, passValue);
            doneText = "GrowID bot added";
        } else if (identValue.startsWith("1//")) {
            idx = NativeBridge.addBot("", identValue);
            doneText = "Google bot added";
        } else {
            String[] rec = parseColonRecord(identValue);
            if (rec != null) {
                if (idValue.isEmpty()) idValue = rec[0];
                if (macValue.isEmpty()) macValue = rec[1];
                if (ridValue.isEmpty()) ridValue = rec[2];
                if (wkValue.isEmpty()) wkValue = rec[3];
                identValue = rec[4];
                if (platformValue.isEmpty()) platformValue = rec[5];
            }
            custom = true;
        }
        if (custom) {
            if (idValue.isEmpty()) idValue = identValue.contains("@") ? identValue : "bot" + randomDigits(5);
            if (macValue.isEmpty()) macValue = randomMac();
            if (ridValue.isEmpty()) ridValue = randomHex(32);
            if (wkValue.isEmpty()) wkValue = "NONE0";
            if (hashValue.isEmpty()) hashValue = "-" + randomDigits(10);
            if (platformValue.isEmpty()) platformValue = "2";
            String tokenValue = idValue + "|" + macValue + "|" + ridValue + "|" + wkValue + "|" +
                    hashValue + "|" + identValue + "|" + platformValue;
            if (!NativeBridge.validateToken(tokenValue)) {
                setMessage("Invalid custom token record.", true);
                return;
            }
            idx = NativeBridge.addBot("", tokenValue);
            doneText = "Custom bot added";
        }
        NativeBridge.setBotExtras(idx, proxyValue, otpValue);
        act.selected = idx;
        finishAdd(doneText);
    }

    private void loadBots() {
        String json = NativeBridge.loadBots();
        int loaded = 0;
        String err = "";
        try {
            JSONObject o = new JSONObject(json == null ? "{}" : json);
            loaded = o.optInt("loaded", 0);
            err = o.optString("error", "");
        } catch (Exception e) {
            err = "invalid response";
        }
        if (loaded > 0) {
            act.reload();
            act.selected = act.snap.bots.isEmpty() ? -1 : act.snap.bots.size() - 1;
            if (afterChange != null) afterChange.run();
            if (dialog != null) dialog.dismiss();
            act.toast("Loaded " + loaded + " bot(s) from bot.json");
        } else {
            setMessage("Load failed: " + (err.isEmpty() ? "no new bot loaded" : err), true);
        }
    }
}
