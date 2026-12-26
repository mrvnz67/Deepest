package com.deepest.app;

import android.graphics.Typeface;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;

public class DebugScreen extends LinearLayout {
    private final MainActivity act;
    private static final String[] CATS = {
            "Generic Packet [CLIENT]",
            "Raw Packet [CLIENT]",
            "Update Packet [SERVER]",
            "Track Packet [SERVER]",
            "Game Message [SERVER]",
            "Variant List [SERVER]",
            "Generic Packet [SERVER]"
    };
    private final TextView[] catBtns = new TextView[CATS.length];
    private final ScrollView scroller;
    private final TextView logView;
    private final TextView statusView;
    private String sig = "";

    public DebugScreen(MainActivity act) {
        super(act);
        this.act = act;
        setOrientation(VERTICAL);
        setBackgroundColor(Ui.PANEL2);
        setPadding(Ui.dp(10), Ui.dp(8), Ui.dp(10), Ui.dp(8));

        TextView title = Ui.bold(act, "DEBUG", Ui.MUTED, 10f);
        title.setLetterSpacing(0.08f);
        addView(title, Ui.matchWidth());

        statusView = Ui.text(act, "Packet debug categories (per selected bot)", 10.5f, Ui.TEXT_SECONDARY, false);
        LinearLayout.LayoutParams stLp = Ui.matchWidth();
        stLp.topMargin = Ui.dp(2);
        stLp.bottomMargin = Ui.dp(5);
        addView(statusView, stLp);

        LinearLayout rowA = Ui.row(act);
        for (int i = 0; i < 4; ++i) {
            rowA.addView(catButton(i), catLp(i > 0));
        }
        addView(rowA, Ui.matchWidth());

        LinearLayout rowB = Ui.row(act);
        LinearLayout.LayoutParams rowBLp = Ui.matchWidth();
        rowBLp.topMargin = Ui.dp(4);
        for (int i = 4; i < CATS.length; ++i) {
            rowB.addView(catButton(i), catLp(i > 4));
        }
        addView(rowB, rowBLp);

        LinearLayout actions = Ui.row(act);
        LinearLayout.LayoutParams actLp = Ui.matchWidth();
        actLp.topMargin = Ui.dp(6);
        actLp.bottomMargin = Ui.dp(6);
        TextView clearBtn = Ui.button(act, "Clear", false, false);
        clearBtn.setOnClickListener(v -> {
            int idx = act.selectedBot();
            if (idx < 0 || idx >= act.snap.bots.size()) {
                act.toast("Select a bot first");
                return;
            }
            NativeBridge.clearBotDebugLog(idx);
            sig = "";
            refresh();
            act.toast("Debug log cleared");
        });
        actions.addView(clearBtn, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        TextView saveBtn = Ui.button(act, "Save", false, false);
        saveBtn.setOnClickListener(v -> saveLog());
        LinearLayout.LayoutParams saveLp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        saveLp.leftMargin = Ui.dp(6);
        actions.addView(saveBtn, saveLp);
        addView(actions, actLp);

        scroller = new ScrollView(act);
        scroller.setVerticalScrollBarEnabled(false);
        logView = Ui.text(act, "Debug log empty.", 10.5f, Ui.TEXT_SECONDARY, false);
        logView.setTypeface(Typeface.MONOSPACE);
        logView.setLineSpacing(Ui.dp(2), 1f);
        logView.setTextIsSelectable(true);
        logView.setPadding(Ui.dp(8), Ui.dp(8), Ui.dp(8), Ui.dp(8));
        logView.setBackground(Ui.shape(Ui.INSET, 6f, Ui.BORDER, 1f));
        scroller.addView(logView, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        addView(scroller, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
    }

    private LinearLayout.LayoutParams catLp(boolean withLeftMargin) {
        LinearLayout.LayoutParams lp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        if (withLeftMargin) lp.leftMargin = Ui.dp(4);
        return lp;
    }

    private TextView catButton(int bit) {
        TextView b = Ui.text(act, CATS[bit], 9.5f, Ui.TEXT_SECONDARY, true);
        b.setGravity(Gravity.CENTER);
        b.setPadding(Ui.dp(4), Ui.dp(7), Ui.dp(4), Ui.dp(7));
        b.setClickable(true);
        b.setFocusable(true);
        b.setOnClickListener(v -> toggleCat(bit));
        catBtns[bit] = b;
        return b;
    }

    private void toggleCat(int bit) {
        int idx = act.selectedBot();
        if (idx < 0 || idx >= act.snap.bots.size()) {
            act.toast("Select a bot first");
            return;
        }
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        AutomationConfig cfg = b.automation.copy();
        cfg.debugMask ^= (1 << bit);
        b.automation.debugMask = cfg.debugMask;
        NativeBridge.setBotAutomation(idx, cfg.toJson().toString());
        syncCats(cfg.debugMask);
    }

    private void syncCats(int mask) {
        for (int i = 0; i < catBtns.length; ++i) {
            TextView b = catBtns[i];
            if (b == null) continue;
            boolean on = (mask & (1 << i)) != 0;
            b.setTextColor(on ? Ui.TEXT : Ui.TEXT_SECONDARY);
            if (on) b.setBackground(Ui.shape(Ui.ACCENT_DEEP, 6f, Ui.ACCENT, 1f));
            else b.setBackground(Ui.shape(Ui.INSET, 6f, Ui.BORDER, 1f));
        }
    }

    private void saveLog() {
        int idx = act.selectedBot();
        if (idx < 0 || idx >= act.snap.bots.size()) {
            act.toast("Select a bot first");
            return;
        }
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        try {
            File f = new File(act.getFilesDir(), "debug_log_" + idx + ".txt");
            FileOutputStream out = new FileOutputStream(f);
            out.write((b.debug == null ? "" : b.debug).getBytes(StandardCharsets.UTF_8));
            out.close();
            act.toast("Saved: " + f.getAbsolutePath());
        } catch (Exception e) {
            act.toast("Save failed: " + e.getMessage());
        }
    }

    public void refresh() {
        int idx = act.selectedBot();
        if (idx < 0 || idx >= act.snap.bots.size()) {
            syncCats(0);
            if (!"none".equals(sig)) {
                sig = "none";
                logView.setText("No bot selected.");
                statusView.setText("Select a bot to configure debug");
            }
            return;
        }
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        int mask = b.automation == null ? 0 : b.automation.debugMask;
        syncCats(mask);
        int on = 0;
        for (int i = 0; i < CATS.length; ++i) if ((mask & (1 << i)) != 0) ++on;
        statusView.setText(on == 0 ? "Packet debug categories (all off)"
                : "Packet debug categories (" + on + " active)");
        String dbg = b.debug == null ? "" : b.debug;
        String text = dbg.isEmpty() ? "Debug log empty. Enable categories above to capture packets." : dbg;
        String s = idx + "|" + mask + "|" + dbg.length() + "|" + (dbg.isEmpty() ? "" : dbg.substring(Math.max(0, dbg.length() - 64)));
        if (s.equals(sig)) return;
        sig = s;
        logView.setText(text);
        scroller.post(() -> scroller.fullScroll(ScrollView.FOCUS_DOWN));
    }
}
