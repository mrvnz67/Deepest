package com.deepest.app;

import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.Locale;

public class AutomationScreen implements TabScreen {
    private final MainActivity act;
    private static int moduleTab = 0;
    private static final String[] MODULES = {"Rotation", "PNB", "Move", "BF ID", "Spam", "Plant", "Harvest", "Geiger", "Ghost"};
    private TextView bfStatusView;

    private LinearLayout rootCol;
    private TextView[] moduleBtns = new TextView[MODULES.length];
    private LinearLayout contentCard;
    private TextView botNameView;
    private String builtKey = "";
    private AutomationConfig draft = new AutomationConfig();
    private AutomationConfig baseDraft = new AutomationConfig();
    private int builtModule = -1;
    private int builtIndex = -1;

    public AutomationScreen(MainActivity act) {
        this.act = act;
    }

    @Override
    public View build() {
        LinearLayout root = Ui.col(act);
        root.setBackgroundColor(Ui.BG);
        root.setPadding(Ui.dp(12), Ui.dp(12), Ui.dp(12), 0);

        LinearLayout tabBar = Ui.row(act);
        tabBar.setBackground(Ui.shape(Ui.PANEL, 12f, Ui.BORDER, 1f));
        tabBar.setPadding(Ui.dp(8), Ui.dp(8), Ui.dp(8), Ui.dp(8));
        android.widget.HorizontalScrollView tabScroll = new android.widget.HorizontalScrollView(act);
        tabScroll.setHorizontalScrollBarEnabled(false);
        LinearLayout tabRow = Ui.row(act);
        for (int i = 0; i < MODULES.length; ++i) {
            final int idx = i;
            TextView b = Ui.button(act, MODULES[i], false, false);
            b.setTextSize(12.5f);
            b.setMinWidth(Ui.dp(64));
            b.setPadding(Ui.dp(12), Ui.dp(6), Ui.dp(12), Ui.dp(6));
            Ui.singleLine(b);
            b.setOnClickListener(v -> {
                moduleTab = idx;
                styleModuleTabs();
                rebuildContent();
                tabScroll.smoothScrollTo(Math.max(0, b.getLeft() - Ui.dp(16)), 0);
            });
            LinearLayout.LayoutParams lp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, Ui.dp(32));
            if (i > 0) lp.leftMargin = Ui.dp(4);
            moduleBtns[i] = b;
            tabRow.addView(b, lp);
        }
        tabScroll.addView(tabRow, new android.widget.HorizontalScrollView.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        tabBar.addView(tabScroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(tabBar, Ui.matchWidth());
        View gap = new View(act);
        gap.setLayoutParams(new LinearLayout.LayoutParams(1, Ui.dp(8)));
        root.addView(gap);

        ScrollView sv = new ScrollView(act);
        sv.setFillViewport(true);
        sv.setVerticalScrollBarEnabled(false);
        LinearLayout scrollContent = Ui.col(act);
        scrollContent.setPadding(0, 0, 0, Ui.dp(12));
        contentCard = Ui.card(act);
        scrollContent.addView(contentCard, Ui.matchWidth());
        sv.addView(scrollContent, new ScrollView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        LinearLayout.LayoutParams svlp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f);
        root.addView(sv, svlp);

        styleModuleTabs();
        builtKey = "";
        return root;
    }

    private void styleModuleTabs() {
        for (int i = 0; i < moduleBtns.length; ++i) {
            boolean active = i == moduleTab;
            moduleBtns[i].setBackground(Ui.pressable(active ? Ui.ROW_ACTIVE : Ui.PANEL2,
                    active ? 0xFF143049 : Ui.HOVER, 8f, active ? Ui.BORDER_SOFT : Ui.BORDER, 1f));
            moduleBtns[i].setTextColor(active ? Ui.TEXT : Ui.TEXT_SECONDARY);
        }
    }

    private String currentKey() {
        int idx = act.selectedBot();
        if (idx < 0) return "empty";
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        return idx + "|" + b.id;
    }

    private View spaceY(int dp) {
        View v = new View(act);
        v.setLayoutParams(new LinearLayout.LayoutParams(1, Ui.dp(dp)));
        return v;
    }

    private View panelHeader(String title) {
        TextView t = Ui.bold(act, title, Ui.MUTED, 11f);
        t.setPadding(0, 0, 0, 0);
        LinearLayout.LayoutParams lp = Ui.matchWidth();
        lp.topMargin = Ui.dp(4);
        lp.bottomMargin = Ui.dp(8);
        t.setLayoutParams(lp);
        return t;
    }

    private static final int LABEL_W = 96;
    private static final int FIELD_W = 190;

    private LinearLayout inputRow(String label, EditText field) {
        LinearLayout r = Ui.row(act);
        r.setGravity(Gravity.CENTER_VERTICAL);
        TextView l = Ui.label(act, label, Ui.TEXT_SECONDARY, 12f);
        Ui.singleLine(l);
        r.addView(l, Ui.lp(Ui.dp(LABEL_W), ViewGroup.LayoutParams.WRAP_CONTENT));
        LinearLayout.LayoutParams flp = Ui.lp(Ui.dp(FIELD_W), Ui.dp(32));
        flp.leftMargin = Ui.dp(8);
        r.addView(field, flp);
        return r;
    }

    private void push() {
        int idx = act.selectedBot();
        if (idx >= 0) {
            act.pushAutomationDiff(idx, baseDraft, draft);
            baseDraft = draft.copy();
        }
    }

    private void rebuildContent() {
        if (contentCard == null) return;
        contentCard.removeAllViews();
        int idx = act.selectedBot();
        if (idx < 0) {
            contentCard.addView(Ui.hint(act, "Add or select a bot first to configure automation."));
            botNameView = null;
            builtKey = "empty";
            builtModule = -1;
            return;
        }
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        if (!builtKey.equals(currentKey())) {
            baseDraft = b.automation.copy();
            draft = b.automation.copy();
            builtKey = currentKey();
        }
        builtIndex = idx;
        builtModule = moduleTab;
        contentCard.addView(Ui.section(act, "Bot automation"), Ui.matchWidth());
        botNameView = Ui.bold(act, b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name, Ui.TEXT, 13f);
        botNameView.setPadding(0, Ui.dp(2), 0, Ui.dp(12));
        contentCard.addView(botNameView, Ui.matchWidth());

        bfStatusView = null;
        if (moduleTab == 0) buildRotation();
        else if (moduleTab == 1) buildPnb();
        else if (moduleTab == 2) buildMove();
        else if (moduleTab == 3) buildBfId();
        else if (moduleTab == 4) buildSpam();
        else if (moduleTab == 5) buildPlant();
        else if (moduleTab == 6) buildHarvest();
        else if (moduleTab == 7) buildGeiger();
        else buildGhost();
    }

    private void buildRotation() {

        contentCard.addView(Ui.toggleRow(act, "Enable Rotation", draft.rotationEnabled, v -> {
            draft.rotationEnabled = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(8));

        EditText world = Ui.inputValue(act, "Rotation world|id", draft.rotationWorld);
        Ui.bindText(world, s -> {
            draft.rotationWorld = s.trim();
            push();
        });
        contentCard.addView(inputRow("World", world), Ui.matchWidth());
        contentCard.addView(spaceY(6));

        draft.rotationSeedId = clamp(draft.rotationSeedId, 1, 50000);
        if (draft.rotationBlockId < 1 || draft.rotationBlockId != draft.rotationSeedId - 1) {
            draft.rotationBlockId = Math.max(1, draft.rotationSeedId - 1);
        }

        LinearLayout treeRow = Ui.row(act);
        treeRow.addView(Ui.label(act, "Tree = Seed ID", Ui.TEXT_SECONDARY, 12f), Ui.lp(Ui.dp(LABEL_W), ViewGroup.LayoutParams.WRAP_CONTENT));
        final TextView blockLabel = Ui.label(act, "Block: " + draft.rotationBlockId, Ui.TEXT_SECONDARY, 12f);
        Ui.singleLine(blockLabel);
        EditText treeField = Ui.intFieldLabeled(act, "", draft.rotationSeedId, v -> {
            draft.rotationSeedId = clamp(v, 1, 50000);
            draft.rotationBlockId = Math.max(1, draft.rotationSeedId - 1);
            blockLabel.setText("Block: " + draft.rotationBlockId);
            push();
        });
        treeRow.addView(treeField, Ui.lp(Ui.dp(110), Ui.dp(32)));
        LinearLayout.LayoutParams bllp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        bllp.leftMargin = Ui.dp(10);
        treeRow.addView(blockLabel, bllp);
        contentCard.addView(treeRow, Ui.matchWidth());
        contentCard.addView(spaceY(6));

        EditText maxBlockField = Ui.intFieldLabeled(act, "", draft.rotationMaxBlock, v -> {
            draft.rotationMaxBlock = clamp(v, 1, 5000);
            push();
        });
        contentCard.addView(inputRow("Max Block", maxBlockField), Ui.matchWidth());
        contentCard.addView(spaceY(8));

        contentCard.addView(panelHeader("Delays (ms)"));
        draft.rotationBreakDelayMs = clamp(draft.rotationBreakDelayMs, 250, 1000);
        draft.rotationPunchDelayMs = clamp(draft.rotationPunchDelayMs, 250, 1000);
        draft.rotationHarvestDelayMs = clamp(draft.rotationHarvestDelayMs, 250, 1000);
        draft.rotationPlantDelayMs = clamp(draft.rotationPlantDelayMs, 250, 1000);

        LinearLayout delays1 = Ui.row(act);
        delays1.addView(delaySlider("Break Delay", draft.rotationBreakDelayMs, v -> {
            draft.rotationBreakDelayMs = clamp(v, 250, 1000);
            push();
        }), Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        LinearLayout.LayoutParams d2 = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        d2.leftMargin = Ui.dp(10);
        delays1.addView(delaySlider("Place Delay", draft.rotationPunchDelayMs, v -> {
            draft.rotationPunchDelayMs = clamp(v, 250, 1000);
            push();
        }), d2);
        contentCard.addView(delays1, Ui.matchWidth());
        contentCard.addView(spaceY(7));

        LinearLayout delays2 = Ui.row(act);
        delays2.addView(delaySlider("Harvest Delay", draft.rotationHarvestDelayMs, v -> {
            draft.rotationHarvestDelayMs = clamp(v, 250, 1000);
            push();
        }), Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        LinearLayout.LayoutParams d4 = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        d4.leftMargin = Ui.dp(10);
        delays2.addView(delaySlider("Plant Delay", draft.rotationPlantDelayMs, v -> {
            draft.rotationPlantDelayMs = clamp(v, 250, 1000);
            push();
        }), d4);
        contentCard.addView(delays2, Ui.matchWidth());
    }

    private LinearLayout delaySlider(String label, int value, Ui.IntSink sink) {
        return Ui.labeledSeek(act, label, 250, 1000, clamp(value, 250, 1000), v -> sink.set(clamp(v, 250, 1000)));
    }

    private int clamp(int v, int lo, int hi) {
        return Math.max(lo, Math.min(hi, v));
    }

    private LinearLayout compactToggle(String label, boolean checked, java.util.function.Consumer<Boolean> onChange) {
        LinearLayout r = Ui.row(act);
        r.setGravity(Gravity.CENTER_VERTICAL);
        TextView l = Ui.label(act, label, Ui.TEXT_SECONDARY, 12f);
        Ui.singleLine(l);
        r.addView(l, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        android.widget.Switch sw = Ui.switchView(act, checked);
        sw.setScaleX(0.8f);
        sw.setScaleY(0.8f);
        sw.setOnCheckedChangeListener((b, v) -> onChange.accept(v));
        r.addView(sw, Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return r;
    }

    private void buildPnb() {
        contentCard.addView(panelHeader("Loop"));
        contentCard.addView(Ui.toggleRow(act, "PNB Loop", draft.autoFarm, v -> {
            draft.autoFarm = v;
            push();
        }), Ui.matchWidth());

        LinearLayout topToggles = Ui.row(act);
        LinearLayout.LayoutParams t1 = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        t1.topMargin = Ui.dp(4);
        topToggles.addView(compactToggle("Auto Collect", draft.autoCollect, v -> {
            draft.autoCollect = v;
            push();
        }), t1);
        LinearLayout.LayoutParams t2 = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        t2.leftMargin = Ui.dp(12);
        t2.topMargin = Ui.dp(4);
        topToggles.addView(compactToggle("Anti Gems", draft.antiTakeGems, v -> {
            draft.antiTakeGems = v;
            push();
        }), t2);
        contentCard.addView(topToggles, Ui.matchWidth());
        contentCard.addView(spaceY(10));

        contentCard.addView(panelHeader("Pattern"));
        LinearLayout mid = Ui.row(act);
        mid.setGravity(Gravity.TOP);

        LinearLayout gridCard = Ui.col(act);
        gridCard.setBackground(Ui.shape(Ui.INSET, 10f, Ui.BORDER, 1f));
        gridCard.setPadding(Ui.dp(10), Ui.dp(8), Ui.dp(10), Ui.dp(8));
        TextView patTitle = Ui.label(act, "PNB pattern", Ui.TEXT_SECONDARY, 11.5f);
        gridCard.addView(patTitle);
        final int boxSize = 26;
        final int gap = 4;
        LinearLayout gridWrap = Ui.col(act);
        LinearLayout.LayoutParams glp = Ui.matchWidth();
        glp.topMargin = Ui.dp(8);
        for (int row = 0; row < 5; ++row) {
            LinearLayout rowView = Ui.row(act);
            for (int col = 0; col < 5; ++col) {
                int idx = row * 5 + col;
                boolean center = (row == 2 && col == 2);
                TextView cell = Ui.text(act, center ? "S" : "", 10f,
                        center ? Ui.MUTED : Ui.TEXT, true);
                cell.setGravity(Gravity.CENTER);
                if (center) {
                    cell.setBackground(Ui.shape(Ui.ROW_ACTIVE, 6f, Ui.BORDER_SOFT, 1f));
                } else {
                    paintCell(cell, draft.box[idx]);
                    cell.setOnClickListener(v -> {
                        draft.box[idx] = !draft.box[idx];
                        paintCell(cell, draft.box[idx]);
                        push();
                    });
                }
                LinearLayout.LayoutParams lp = Ui.lp(Ui.dp(boxSize), Ui.dp(boxSize));
                if (col > 0) lp.leftMargin = Ui.dp(gap);
                if (row > 0) lp.topMargin = Ui.dp(gap);
                rowView.addView(cell, lp);
            }
            gridWrap.addView(rowView);
        }
        gridCard.addView(gridWrap, glp);

        LinearLayout sideCol = Ui.col(act);
        sideCol.setBackground(Ui.shape(Ui.PANEL2, 10f, Ui.BORDER, 1f));
        sideCol.setPadding(Ui.dp(10), Ui.dp(8), Ui.dp(10), Ui.dp(10));
        sideCol.addView(Ui.label(act, "Actions", Ui.TEXT_SECONDARY, 11.5f));
        LinearLayout.LayoutParams actLp = Ui.matchWidth();
        actLp.topMargin = Ui.dp(4);
        sideCol.addView(compactToggle("Put Block", draft.put, v -> {
            draft.put = v;
            push();
        }), actLp);
        sideCol.addView(compactToggle("Break Block", draft.breakBlocks, v -> {
            draft.breakBlocks = v;
            push();
        }), Ui.matchWidth());
        sideCol.addView(compactToggle("Collect", draft.collect, v -> {
            draft.collect = v;
            push();
        }), Ui.matchWidth());
        LinearLayout itemRow = Ui.row(act);
        itemRow.setGravity(Gravity.CENTER_VERTICAL);
        itemRow.addView(Ui.label(act, "Item ID", Ui.TEXT_SECONDARY, 12f), Ui.lp(Ui.dp(LABEL_W), ViewGroup.LayoutParams.WRAP_CONTENT));
        EditText itemField = Ui.intFieldLabeled(act, "", draft.itemId, v -> {
            draft.itemId = Math.max(0, v);
            push();
        });
        LinearLayout.LayoutParams iflp = Ui.lp(Ui.dp(110), Ui.dp(32));
        iflp.leftMargin = Ui.dp(8);
        itemRow.addView(itemField, iflp);
        LinearLayout.LayoutParams irlp = Ui.matchWidth();
        irlp.topMargin = Ui.dp(6);
        sideCol.addView(itemRow, irlp);
        mid.addView(sideCol, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        LinearLayout.LayoutParams gclp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        gclp.leftMargin = Ui.dp(10);
        mid.addView(gridCard, gclp);
        contentCard.addView(mid, Ui.matchWidth());
        contentCard.addView(spaceY(10));

        contentCard.addView(panelHeader("Delays & Radius"));
        LinearLayout rowA = Ui.row(act);
        rowA.addView(Ui.labeledSeek(act, "Punch Delay ms", 50, 750, clamp(draft.punchDelayMs, 50, 750), v -> {
            draft.punchDelayMs = v;
            push();
        }), Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        LinearLayout.LayoutParams pa = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        pa.leftMargin = Ui.dp(12);
        rowA.addView(Ui.labeledSeek(act, "Place Delay ms", 50, 750, clamp(draft.placeDelayMs, 50, 750), v -> {
            draft.placeDelayMs = v;
            push();
        }), pa);
        contentCard.addView(rowA, Ui.matchWidth());
        contentCard.addView(spaceY(6));

        LinearLayout rowB = Ui.row(act);
        rowB.addView(Ui.labeledSeek(act, "Collect Radius", 1, 20, clamp(draft.collectRadius, 1, 20), v -> {
            draft.collectRadius = v;
            push();
        }), Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        LinearLayout.LayoutParams pb = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        pb.leftMargin = Ui.dp(12);
        rowB.addView(Ui.labeledSeek(act, "Collect Delay ms", 50, 1000, clamp(draft.collectDelayMs, 50, 1000), v -> {
            draft.collectDelayMs = v;
            push();
        }), pb);
        contentCard.addView(rowB, Ui.matchWidth());
    }

    private void paintCell(TextView cell, boolean on) {
        cell.setBackground(Ui.shape(on ? Ui.ACCENT_DEEP : Ui.INSET, 6f, on ? Ui.ACCENT : Ui.BORDER_SOFT, 1f));
    }

    private void buildMove() {
        contentCard.addView(Ui.toggleRow(act, "Enable Move", draft.moveEnabled, v -> {
            draft.moveEnabled = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(8));

        contentCard.addView(panelHeader("Worlds & Item"));
        EditText item = Ui.intFieldLabeled(act, "Item ID", draft.moveItemId, v -> {
            draft.moveItemId = clamp(v, 0, 100000);
            push();
        });
        contentCard.addView(inputRow("Item ID", item), Ui.matchWidth());
        contentCard.addView(spaceY(6));

        EditText input = Ui.inputValue(act, "Input world (source drops)", draft.moveInputWorld);
        Ui.bindText(input, s -> {
            draft.moveInputWorld = s.trim();
            push();
        });
        contentCard.addView(inputRow("Input world", input), Ui.matchWidth());
        contentCard.addView(spaceY(6));

        EditText output = Ui.inputValue(act, "Output world (drop target)", draft.moveOutputWorld);
        Ui.bindText(output, s -> {
            draft.moveOutputWorld = s.trim();
            push();
        });
        contentCard.addView(inputRow("Output world", output), Ui.matchWidth());
        contentCard.addView(spaceY(10));

        contentCard.addView(panelHeader("Delivery"));
        String[] modes = {"Vertical", "Horizontal", "Add to Vend"};
        final TextView[] modeBtns = new TextView[modes.length];
        LinearLayout modeRow = Ui.row(act);
        for (int i = 0; i < modes.length; ++i) {
            final int mode = i;
            TextView b = Ui.button(act, modes[i], false, false);
            b.setTextSize(12f);
            b.setPadding(Ui.dp(12), Ui.dp(6), Ui.dp(12), Ui.dp(6));
            Ui.singleLine(b);
            modeBtns[i] = b;
            b.setOnClickListener(v -> {
                draft.moveDropMode = mode;
                for (int j = 0; j < modeBtns.length; ++j) {
                    boolean on = j == mode;
                    modeBtns[j].setBackground(Ui.pressable(on ? Ui.ROW_ACTIVE : Ui.PANEL2,
                            on ? 0xFF143049 : Ui.HOVER, 8f, on ? Ui.BORDER_SOFT : Ui.BORDER, 1f));
                    modeBtns[j].setTextColor(on ? Ui.TEXT : Ui.TEXT_SECONDARY);
                }
                push();
            });
            LinearLayout.LayoutParams lp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, Ui.dp(32));
            if (i > 0) lp.leftMargin = Ui.dp(6);
            modeRow.addView(b, lp);
        }
        for (int j = 0; j < modeBtns.length; ++j) {
            boolean on = j == draft.moveDropMode;
            modeBtns[j].setBackground(Ui.pressable(on ? Ui.ROW_ACTIVE : Ui.PANEL2,
                    on ? 0xFF143049 : Ui.HOVER, 8f, on ? Ui.BORDER_SOFT : Ui.BORDER, 1f));
            modeBtns[j].setTextColor(on ? Ui.TEXT : Ui.TEXT_SECONDARY);
        }
        contentCard.addView(modeRow, Ui.matchWidth());
        contentCard.addView(spaceY(10));

        contentCard.addView(panelHeader("Delay"));
        contentCard.addView(Ui.labeledSeek(act, "Step Delay ms", 50, 1000, clamp(draft.moveStepDelayMs, 50, 1000), v -> {
            draft.moveStepDelayMs = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(3));
    }

    private void buildBfId() {

        contentCard.addView(Ui.toggleRow(act, "Enable BF ID", draft.bfIdEnabled, v -> {
            draft.bfIdEnabled = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(8));

        contentCard.addView(panelHeader("Target & Source"));
        EditText world = Ui.inputValue(act, "Target world", draft.bfIdWorld);
        Ui.bindText(world, s -> {
            draft.bfIdWorld = s.trim();
            push();
        });
        contentCard.addView(inputRow("World", world), Ui.matchWidth());
        contentCard.addView(spaceY(6));

        EditText webhook = Ui.inputValue(act, "https://discord.com/api/webhooks/...", draft.bfIdWebhook);
        Ui.bindText(webhook, s -> {
            draft.bfIdWebhook = s.trim();
            push();
        });
        contentCard.addView(inputRow("Webhook", webhook), Ui.matchWidth());
        contentCard.addView(spaceY(6));

        EditText wordlist = Ui.inputValue(act, "URL wordlist (empty = default)", draft.bfIdWordlist);
        Ui.bindText(wordlist, s -> {
            draft.bfIdWordlist = s.trim();
            push();
        });
        contentCard.addView(inputRow("Wordlist", wordlist), Ui.matchWidth());
        contentCard.addView(spaceY(8));

        contentCard.addView(panelHeader("Status"));
        bfStatusView = Ui.text(act, "Status: idle", 11.5f, Ui.TEXT_SECONDARY, false);
        bfStatusView.setBackground(Ui.shape(Ui.INSET, 6f, Ui.BORDER_SOFT, 1f));
        bfStatusView.setPadding(Ui.dp(9), Ui.dp(7), Ui.dp(9), Ui.dp(7));
        contentCard.addView(bfStatusView, Ui.matchWidth());
    }

    private void buildPlant() {
        contentCard.addView(Ui.toggleRow(act, "Enable Plant", draft.plantEnabled, v -> {
            draft.plantEnabled = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(8));

        contentCard.addView(panelHeader("Target & Source"));
        draft.plantSeedId = clamp(draft.plantSeedId, 1, 50000);
        LinearLayout seedRow = Ui.row(act);
        seedRow.addView(Ui.label(act, "Seed ID", Ui.TEXT_SECONDARY, 12f), Ui.lp(Ui.dp(LABEL_W), ViewGroup.LayoutParams.WRAP_CONTENT));
        EditText seedField = Ui.intFieldLabeled(act, "", draft.plantSeedId, v -> {
            draft.plantSeedId = clamp(v, 1, 50000);
            push();
        });
        LinearLayout.LayoutParams sflp = Ui.lp(Ui.dp(110), Ui.dp(32));
        sflp.leftMargin = Ui.dp(8);
        seedRow.addView(seedField, sflp);
        contentCard.addView(seedRow, Ui.matchWidth());
        contentCard.addView(spaceY(6));

        EditText world = Ui.inputValue(act, "World Farm", draft.plantWorld);
        Ui.bindText(world, s -> {
            draft.plantWorld = s.trim();
            push();
        });
        contentCard.addView(inputRow("Farm World", world), Ui.matchWidth());
        contentCard.addView(spaceY(6));

        EditText storage = Ui.inputValue(act, "World Storage Seed", draft.plantStorageWorld);
        Ui.bindText(storage, s -> {
            draft.plantStorageWorld = s.trim();
            push();
        });
        contentCard.addView(inputRow("Seed World", storage), Ui.matchWidth());
        contentCard.addView(spaceY(8));
        contentCard.addView(panelHeader("Delay (ms)"));
        draft.plantDelayMs = clamp(draft.plantDelayMs, 250, 1000);
        contentCard.addView(delaySlider("Plant Delay", draft.plantDelayMs, v -> {
            draft.plantDelayMs = clamp(v, 250, 1000);
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(6));
        draft.plantStorageDelayMs = clamp(draft.plantStorageDelayMs, 250, 1000);
        contentCard.addView(delaySlider("Storage Delay", draft.plantStorageDelayMs, v -> {
            draft.plantStorageDelayMs = clamp(v, 250, 1000);
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(8));
    }

    private void buildHarvest() {
        contentCard.addView(Ui.toggleRow(act, "Enable Harvest", draft.harvestEnabled, v -> {
            draft.harvestEnabled = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(Ui.toggleRow(act, "Harvest Only", draft.harvestOnly, v -> {
            draft.harvestOnly = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(8));

        contentCard.addView(panelHeader("Target & Storage"));
        draft.harvestTreeId = clamp(draft.harvestTreeId, 1, 50000);
        LinearLayout treeRow = Ui.row(act);
        treeRow.addView(Ui.label(act, "Tree ID", Ui.TEXT_SECONDARY, 12f), Ui.lp(Ui.dp(LABEL_W), ViewGroup.LayoutParams.WRAP_CONTENT));
        final TextView blockLabel = Ui.label(act, "Block: " + Math.max(1, draft.harvestTreeId - 1), Ui.TEXT_SECONDARY, 12f);
        Ui.singleLine(blockLabel);
        EditText treeField = Ui.intFieldLabeled(act, "", draft.harvestTreeId, v -> {
            draft.harvestTreeId = clamp(v, 1, 50000);
            blockLabel.setText("Block: " + Math.max(1, draft.harvestTreeId - 1));
            push();
        });
        LinearLayout.LayoutParams tflp = Ui.lp(Ui.dp(110), Ui.dp(32));
        tflp.leftMargin = Ui.dp(8);
        treeRow.addView(treeField, tflp);
        LinearLayout.LayoutParams bllp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        bllp.leftMargin = Ui.dp(10);
        treeRow.addView(blockLabel, bllp);
        contentCard.addView(treeRow, Ui.matchWidth());
        contentCard.addView(spaceY(6));

        EditText world = Ui.inputValue(act, "World Farm", draft.harvestWorld);
        Ui.bindText(world, s -> {
            draft.harvestWorld = s.trim();
            push();
        });
        contentCard.addView(inputRow("Farm World", world), Ui.matchWidth());
        contentCard.addView(spaceY(6));

        EditText storage = Ui.inputValue(act, "Storage World", draft.harvestStorageWorld);
        Ui.bindText(storage, s -> {
            draft.harvestStorageWorld = s.trim();
            push();
        });
        contentCard.addView(inputRow("Storage", storage), Ui.matchWidth());
        contentCard.addView(spaceY(8));
        contentCard.addView(panelHeader("Delay (ms)"));
        draft.harvestDelayMs = clamp(draft.harvestDelayMs, 250, 1000);
        contentCard.addView(delaySlider("Harvest Delay", draft.harvestDelayMs, v -> {
            draft.harvestDelayMs = clamp(v, 250, 1000);
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(8));
    }

    private void buildGeiger() {
        contentCard.addView(Ui.toggleRow(act, "Enable Geiger", draft.geigerEnabled, v -> {
            draft.geigerEnabled = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(8));

        contentCard.addView(panelHeader("Worlds"));
        EditText hunt = Ui.inputValue(act, "HUNT1, HUNT2:door", draft.geigerHuntWorlds);
        Ui.bindText(hunt, s -> {
            draft.geigerHuntWorlds = s.trim();
            push();
        });
        contentCard.addView(inputRow("Hunt Worlds", hunt), Ui.matchWidth());
        contentCard.addView(spaceY(6));
        EditText depot = Ui.inputValue(act, "STORAGE1, STORAGE2", draft.geigerDepotWorlds);
        Ui.bindText(depot, s -> {
            draft.geigerDepotWorlds = s.trim();
            push();
        });
        contentCard.addView(inputRow("Storage Reward", depot), Ui.matchWidth());
        contentCard.addView(spaceY(6));
        EditText pickup = Ui.inputValue(act, "STORAGE1, STORAGE2", draft.geigerPickupWorlds);
        Ui.bindText(pickup, s -> {
            draft.geigerPickupWorlds = s.trim();
            push();
        });
        contentCard.addView(inputRow("Storage Geiger", pickup), Ui.matchWidth());
        contentCard.addView(spaceY(8));
    }

    private void buildGhost() {
        contentCard.addView(Ui.toggleRow(act, "Enable Ghost", draft.ghostEnabled, v -> {
            draft.ghostEnabled = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(8));

        contentCard.addView(panelHeader("Ghost Worlds"));
        EditText ghost = Ui.inputValue(act, "GHOST", draft.ghostWorld);
        Ui.bindText(ghost, s -> {
            String v = s.trim();
            int cut = v.length();
            for (char del : new char[]{',', ';', '\n'}) {
                int p = v.indexOf(del);
                if (p >= 0 && p < cut) cut = p;
            }
            draft.ghostWorld = v.substring(0, cut).trim();
            push();
        });
        contentCard.addView(inputRow("World", ghost), Ui.matchWidth());
        contentCard.addView(spaceY(6));
        EditText storage = Ui.inputValue(act, "STORAGE", draft.ghostStorageWorld);
        Ui.bindText(storage, s -> {
            String v = s.trim();
            int cut = v.length();
            for (char del : new char[]{',', ';', '\n'}) {
                int p = v.indexOf(del);
                if (p >= 0 && p < cut) cut = p;
            }
            draft.ghostStorageWorld = v.substring(0, cut).trim();
            push();
        });
        contentCard.addView(inputRow("Storage World", storage), Ui.matchWidth());
        contentCard.addView(spaceY(8));
    }

    private void buildSpam() {

        contentCard.addView(Ui.toggleRow(act, "Enable Spam", draft.spamEnabled, v -> {
            draft.spamEnabled = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(6));
        contentCard.addView(Ui.labeledSeek(act, "Spam Delay ms", 200, 10000, clamp(draft.spamDelayMs, 200, 10000), v -> {
            draft.spamDelayMs = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(8));

        contentCard.addView(panelHeader("Messages"));
        String[] spamTexts = {draft.spamText1, draft.spamText2, draft.spamText3, draft.spamText4};
        for (int i = 0; i < 4; ++i) {
            final int slot = i;
            EditText e = Ui.inputValue(act, "Spam text " + (i + 1) + " (empty = skip)", spamTexts[i]);
            Ui.bindText(e, s -> {
                String v = s.trim();
                if (slot == 0) draft.spamText1 = v;
                else if (slot == 1) draft.spamText2 = v;
                else if (slot == 2) draft.spamText3 = v;
                else draft.spamText4 = v;
                push();
            });
            contentCard.addView(inputRow("Text " + (i + 1), e), Ui.matchWidth());
            contentCard.addView(spaceY(6));
        }
    }

    @Override
    public void refresh() {
        if (contentCard == null) return;
        String key = currentKey();
        if (!key.equals(builtKey) || builtModule != moduleTab) {
            rebuildContent();
        } else if (selectedChanged(builtIndex)) {
            rebuildContent();
        } else if (botNameView != null && act.selectedBot() >= 0) {
            Snapshot.BotInfo b = act.snap.bots.get(act.selectedBot());
            botNameView.setText(b.name == null || b.name.isEmpty() ? "(unnamed)" : b.name);
            if (bfStatusView != null && moduleTab == 3) {
                String st = b.bfStatus == null || b.bfStatus.isEmpty() ? "idle" : b.bfStatus;
                String extra = "  |  tried " + b.bfAttempts + "  found " + b.bfFound +
                        (b.bfLastFound == null || b.bfLastFound.isEmpty() ? "" : "  last " + b.bfLastFound);
                bfStatusView.setText("Status: " + st + extra);
            }
        }
    }

    private boolean selectedChanged(int prev) {
        return act.selectedBot() != prev;
    }
}
