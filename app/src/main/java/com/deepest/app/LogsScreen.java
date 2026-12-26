package com.deepest.app;

import android.graphics.Typeface;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.List;

public class LogsScreen extends LinearLayout {
    private final MainActivity act;
    private final ScrollView scroller;
    private final TextView logView;
    private String sig = "";

    public LogsScreen(MainActivity act) {
        super(act);
        this.act = act;
        setOrientation(VERTICAL);
        setBackgroundColor(Ui.PANEL2);
        setPadding(Ui.dp(10), Ui.dp(8), Ui.dp(10), Ui.dp(8));

        TextView title = Ui.bold(act, "LOGS", Ui.MUTED, 10f);
        title.setLetterSpacing(0.08f);
        addView(title, Ui.matchWidth());

        scroller = new ScrollView(act);
        scroller.setVerticalScrollBarEnabled(false);
        logView = Ui.text(act, "No log entries yet.", 11f, Ui.TEXT_SECONDARY, false);
        logView.setTypeface(Typeface.MONOSPACE);
        logView.setLineSpacing(Ui.dp(2), 1f);
        logView.setTextIsSelectable(true);
        logView.setPadding(Ui.dp(8), Ui.dp(8), Ui.dp(8), Ui.dp(8));
        logView.setBackground(Ui.shape(Ui.INSET, 6f, Ui.BORDER, 1f));
        scroller.addView(logView, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f);
        slp.topMargin = Ui.dp(6);
        addView(scroller, slp);
    }

    public void refresh() {
        int idx = act.selectedBot();
        if (idx < 0 || idx >= act.snap.bots.size()) {
            if (!"none".equals(sig)) {
                sig = "none";
                logView.setText("No bot selected.");
            }
            return;
        }
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        List<String> logs = b.logs;
        int start = Math.max(0, logs.size() - 200);
        StringBuilder sb = new StringBuilder();
        for (int i = start; i < logs.size(); ++i) {
            if (sb.length() > 0) sb.append('\n');
            sb.append(logs.get(i));
        }
        String text = sb.length() == 0 ? "No log entries yet." : sb.toString();
        String s = idx + "|" + logs.size() + "|" + (logs.isEmpty() ? "" : logs.get(logs.size() - 1));
        if (s.equals(sig)) return;
        sig = s;
        logView.setText(text);
        scroller.post(() -> scroller.fullScroll(ScrollView.FOCUS_DOWN));
    }
}
