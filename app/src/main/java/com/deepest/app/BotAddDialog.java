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

public class BotAddDialog {
    private final MainActivity act;
    private final Runnable afterChange;

    private AlertDialog dialog;
    private int mode = 0;
    private EditText name, token, user, pass, customEmail, customMac, customRid, customWk, customHash, customPlatform, customToken;
    private LinearLayout form;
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
        mode = 0;
        LinearLayout content = Ui.col(act);
        content.setPadding(Ui.dp(16), Ui.dp(4), Ui.dp(16), Ui.dp(12));

        message = Ui.text(act, "", 11.5f, Ui.SUCCESS, false);
        message.setPadding(0, Ui.dp(2), 0, Ui.dp(6));

        LinearLayout modeRow = Ui.row(act);
        String[] modes = {"Google Token", "GrowID", "Custom"};
        TextView[] modeBtns = new TextView[3];
        for (int i = 0; i < 3; ++i) {
            final int m = i;
            modeBtns[i] = Ui.button(act, modes[i], i == 0, false);
            LinearLayout.LayoutParams mlp = Ui.lp(0, Ui.dp(30), 1f);
            if (i > 0) mlp.leftMargin = Ui.dp(6);
            modeBtns[i].setOnClickListener(v -> {
                mode = m;
                for (int k = 0; k < 3; ++k) styleModeBtn(modeBtns[k], k == mode);
                rebuildForm();
                message.setText("");
            });
            modeRow.addView(modeBtns[i], mlp);
        }
        content.addView(modeRow, Ui.matchWidth());
        content.addView(spaceY(8));

        form = Ui.col(act);
        content.addView(form, Ui.matchWidth());

        content.addView(message, Ui.matchWidth());
        content.addView(spaceY(4));

        LinearLayout bottom = Ui.row(act);
        TextView loadBtn = Ui.button(act, "Load Bot", false, false);
        loadBtn.setOnClickListener(v -> loadBots());
        bottom.addView(loadBtn, Ui.lp(0, Ui.dp(32), 1f));
        TextView closeBtn = Ui.button(act, "Close", false, false);
        LinearLayout.LayoutParams clp = Ui.lp(0, Ui.dp(32), 1f);
        clp.leftMargin = Ui.dp(8);
        closeBtn.setOnClickListener(v -> {
            if (dialog != null) dialog.dismiss();
        });
        bottom.addView(closeBtn, clp);
        content.addView(bottom, Ui.matchWidth());

        rebuildForm();
        ScrollView sv = Ui.scroll(act, content);
        dialog = act.showDialog("Add Bot Account", sv);
        dialog.setOnDismissListener(d -> act.cancelGoogleLogin());
    }

    private View spaceY(int dp) {
        View v = new View(act);
        v.setLayoutParams(new LinearLayout.LayoutParams(1, Ui.dp(dp)));
        return v;
    }

    private void styleModeBtn(TextView b, boolean active) {
        b.setBackground(Ui.pressable(active ? Ui.ACCENT_DEEP : 0xFF14161F,
                active ? 0xFF452B8A : Ui.HOVER, 2f, active ? Ui.ACCENT : Ui.BORDER_SOFT, 1f));
        b.setTextColor(active ? Ui.TEXT : Ui.TEXT_SECONDARY);
    }

    private void rebuildForm() {
        if (form == null) return;
        form.removeAllViews();
        int labelW = Ui.compact() ? 56 : 64;
        name = Ui.inputValue(act, "Display name", name == null ? "" : name.getText().toString());
        form.addView(Ui.fieldRow(act, "Name", name, labelW), Ui.matchWidth());
        form.addView(spaceY(6));
        if (mode == 0) {
            token = Ui.inputValue(act, "Token record (refresh|cid|mac|wk), ID|MAC|RID|PLATFORM|LTOKEN or provider token",
                    token == null ? "" : token.getText().toString());
            form.addView(Ui.fieldRow(act, "Token", token, labelW), Ui.matchWidth());
            form.addView(spaceY(6));
            LinearLayout row1 = Ui.row(act);
            TextView paste = Ui.button(act, "Paste Clipboard", false, false);
            paste.setOnClickListener(v -> {
                String clip = readClipboard();
                if (clip.isEmpty() || token == null) return;
                String extracted = MainActivity.extractGoogleToken(clip);
                if (!extracted.isEmpty()) {
                    token.setText(extracted);
                    setMessage("Google token extracted from clipboard.", false);
                } else {
                    token.setText(clip);
                }
            });
            row1.addView(paste, Ui.lp(0, Ui.dp(30), 1f));
            TextView openLogin = Ui.button(act, "Open Google Login", false, false);
            LinearLayout.LayoutParams olp = Ui.lp(0, Ui.dp(30), 1f);
            olp.leftMargin = Ui.dp(6);
            openLogin.setOnClickListener(v -> {
                setMessage("Preparing Google login...", false);
                act.startGoogleLogin(new MainActivity.GoogleLoginCallback() {
                    @Override public void onToken(String tokenValue) {
                        if (token != null) token.setText(tokenValue);
                        setMessage("Google token captured. Click Add Google Bot.", false);
                    }
                    @Override public void onMessage(String msg, boolean error) {
                        setMessage(msg, error);
                    }
                });
            });
            row1.addView(openLogin, olp);
            form.addView(row1, Ui.matchWidth());
            form.addView(spaceY(6));
            TextView addGoogle = Ui.button(act, "Add Google Bot", true, false);
            addGoogle.setOnClickListener(v -> submit());
            form.addView(addGoogle, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Ui.dp(32)));
        } else if (mode == 1) {
            user = Ui.inputValue(act, "GrowID username", user == null ? "" : user.getText().toString());
            pass = Ui.inputValue(act, "Password", pass == null ? "" : pass.getText().toString());
            pass.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
            form.addView(Ui.fieldRow(act, "Username", user, labelW), Ui.matchWidth());
            form.addView(spaceY(6));
            form.addView(Ui.fieldRow(act, "Password", pass, labelW), Ui.matchWidth());
            form.addView(spaceY(6));
            TextView addGrow = Ui.button(act, "Add GrowID Bot", true, false);
            addGrow.setOnClickListener(v -> submit());
            form.addView(addGrow, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Ui.dp(32)));
        } else {
            customEmail = Ui.inputValue(act, "Email", customEmail == null ? "" : customEmail.getText().toString());
            customMac = Ui.inputValue(act, "MAC (xx:xx:xx:xx:xx:xx)", customMac == null ? "" : customMac.getText().toString());
            customRid = Ui.inputValue(act, "RID (32 hex)", customRid == null ? "" : customRid.getText().toString());
            customWk = Ui.inputValue(act, "WK (32 hex)", customWk == null ? "" : customWk.getText().toString());
            customHash = Ui.inputValue(act, "Hash", customHash == null ? "" : customHash.getText().toString());
            customPlatform = Ui.inputValue(act, "Platform (e.g. 2)", customPlatform == null ? "2" : customPlatform.getText().toString());
            customToken = Ui.inputValue(act, "LToken", customToken == null ? "" : customToken.getText().toString());
            form.addView(Ui.fieldRow(act, "Email", customEmail, labelW), Ui.matchWidth());
            form.addView(spaceY(5));
            LinearLayout macRow = Ui.row(act);
            macRow.addView(Ui.label(act, "MAC", Ui.TEXT_SECONDARY, 12f), Ui.lp(Ui.dp(labelW), ViewGroup.LayoutParams.WRAP_CONTENT));
            macRow.addView(customMac, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            TextView ridLabel = Ui.label(act, "RID", Ui.TEXT_SECONDARY, 12f);
            LinearLayout.LayoutParams rllp = Ui.lp(Ui.dp(44), ViewGroup.LayoutParams.WRAP_CONTENT);
            rllp.leftMargin = Ui.dp(8);
            macRow.addView(ridLabel, rllp);
            macRow.addView(customRid, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            form.addView(macRow, Ui.matchWidth());
            form.addView(spaceY(5));
            LinearLayout wkRow = Ui.row(act);
            wkRow.addView(Ui.label(act, "WK", Ui.TEXT_SECONDARY, 12f), Ui.lp(Ui.dp(labelW), ViewGroup.LayoutParams.WRAP_CONTENT));
            wkRow.addView(customWk, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            TextView hashLabel = Ui.label(act, "Hash", Ui.TEXT_SECONDARY, 12f);
            LinearLayout.LayoutParams hllp = Ui.lp(Ui.dp(44), ViewGroup.LayoutParams.WRAP_CONTENT);
            hllp.leftMargin = Ui.dp(8);
            wkRow.addView(hashLabel, hllp);
            wkRow.addView(customHash, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            form.addView(wkRow, Ui.matchWidth());
            form.addView(spaceY(5));
            LinearLayout platRow = Ui.row(act);
            platRow.addView(Ui.label(act, "Platform", Ui.TEXT_SECONDARY, 12f), Ui.lp(Ui.dp(labelW), ViewGroup.LayoutParams.WRAP_CONTENT));
            platRow.addView(customPlatform, Ui.lp(Ui.dp(80), ViewGroup.LayoutParams.WRAP_CONTENT));
            TextView ltokLabel = Ui.label(act, "LToken", Ui.TEXT_SECONDARY, 12f);
            LinearLayout.LayoutParams llp = Ui.lp(Ui.dp(54), ViewGroup.LayoutParams.WRAP_CONTENT);
            llp.leftMargin = Ui.dp(8);
            platRow.addView(ltokLabel, llp);
            platRow.addView(customToken, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            form.addView(platRow, Ui.matchWidth());
            form.addView(spaceY(6));
            TextView addCustom = Ui.button(act, "Add Custom Bot", true, false);
            addCustom.setOnClickListener(v -> submit());
            form.addView(addCustom, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Ui.dp(32)));
        }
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

    private void submit() {
        setMessage("", false);
        String nameValue = fieldText(name);
        if (mode == 0) {
            String tokenValue = fieldText(token);
            if (MainActivity.looksLikeGoogleJson(tokenValue)) {
                String extracted = MainActivity.extractGoogleToken(tokenValue);
                if (!extracted.isEmpty()) tokenValue = extracted;
            }
            if (tokenValue.isEmpty()) {
                setMessage("Token is required.", true);
                return;
            }
            if (!NativeBridge.validateToken(tokenValue)) {
                setMessage("Invalid token record.", true);
                return;
            }
            int idx = NativeBridge.addBot(nameValue, tokenValue);
            act.selected = idx;
            finishAdd("Google bot added");
        } else if (mode == 1) {
            String userValue = fieldText(user);
            String passValue = fieldText(pass);
            if (userValue.isEmpty() || passValue.isEmpty()) {
                setMessage("Username and password are required.", true);
                return;
            }
            int idx = NativeBridge.addGrowIdBot(nameValue, userValue, passValue);
            act.selected = idx;
            finishAdd("GrowID bot added");
        } else {
            String email = fieldText(customEmail);
            String mac = fieldText(customMac);
            String rid = fieldText(customRid);
            String wk = fieldText(customWk);
            String hash = fieldText(customHash);
            String plat = fieldText(customPlatform);
            String ltoken = fieldText(customToken);
            if (email.isEmpty() || mac.isEmpty() || rid.isEmpty() || wk.isEmpty() || hash.isEmpty() || plat.isEmpty() || ltoken.isEmpty()) {
                setMessage("All custom fields are required.", true);
                return;
            }
            String tokenValue = email + "|" + mac + ":" + rid + ":" + wk + ":" + hash + ":" + ltoken + "|" + plat;
            if (!NativeBridge.validateToken(tokenValue)) {
                setMessage("Invalid custom token record.", true);
                return;
            }
            int idx = NativeBridge.addBot(nameValue, tokenValue);
            act.selected = idx;
            finishAdd("Custom bot added");
        }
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
