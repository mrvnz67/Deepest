package com.deepest.app;

import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;

public class SettingsScreen implements TabScreen {
    private final MainActivity act;
    private final DebugScreen debug;

    public SettingsScreen(MainActivity act) {
        this.act = act;
        this.debug = new DebugScreen(act);
    }

    @Override
    public View build() {
        LinearLayout root = Ui.col(act);
        root.setBackgroundColor(Ui.BG);
        root.setPadding(Ui.dp(12), Ui.dp(12), Ui.dp(12), Ui.dp(12));
        root.addView(debug, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        return root;
    }

    @Override
    public void refresh() {
        debug.refresh();
    }
}
