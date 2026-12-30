package com.deepest.app;
import android.app.AlertDialog;
import android.content.res.ColorStateList;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.function.Consumer;

public class AutomationScreen implements TabScreen {
    private final MainActivity act;
    private static int moduleTab = 0;
    private static final String[] MODULES = {"Rotation", "PNB", "Move", "BF ID", "Spam", "Plant", "Harvest", "Geiger", "Ghost"};
    private TextView bfStatusView;

    private TextView[] moduleBtns = new TextView[MODULES.length];
    private LinearLayout contentCard;
    private TextView botNameView;
    private String builtKey = "";
    private AutomationConfig draft = new AutomationConfig();
    private AutomationConfig baseDraft = new AutomationConfig();
    private int builtModule = -1;
    private int builtIndex = -1;

    // UI-only state: these controls have no native backend yet (see logic-report.md).
    private boolean moveRestock = false;
    private boolean movePerItem = false;
    private String moveItemPrice = "";
    private String moveBuyPrice = "";

    private static class GardenWorld {
        String world = "";
        String door = "";
        int seed = 3;

        GardenWorld(String world, String door, int seed) {
            this.world = world;
            this.door = door;
            this.seed = seed;
        }
    }

    // Multi-world garden list is UI-only for now; first row mirrors the legacy single-world config.
    private final Map<String, List<GardenWorld>> gardenWorlds = new HashMap<>();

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
        int n = MODULES.length;
        int tabGap = Ui.dp(4);
        int minWidth = Ui.dp(64);
        int avail = Ui.widthPx() - Ui.dp(12 + 12 + 8 + 8);
        boolean fill = n > 0 && avail >= minWidth * n + tabGap * (n - 1);
        int each = fill ? (avail - tabGap * (n - 1)) / n : 0;
        for (int i = 0; i < n; ++i) {
            final int idx = i;
            TextView b = Ui.button(act, MODULES[i], false, false);
            b.setTextSize(12.5f);
            b.setPadding(Ui.dp(12), Ui.dp(6), Ui.dp(12), Ui.dp(6));
            Ui.singleLine(b);
            b.setOnClickListener(v -> {
                moduleTab = idx;
                styleModuleTabs();
                rebuildContent();
                tabScroll.smoothScrollTo(Math.max(0, b.getLeft() - Ui.dp(16)), 0);
            });
            LinearLayout.LayoutParams lp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, Ui.dp(32));
            if (fill) {
                b.setMinWidth(0);
                lp.width = i == n - 1 ? avail - (each + tabGap) * (n - 1) : each;
            } else {
                b.setMinWidth(minWidth);
            }
            if (i > 0) lp.leftMargin = tabGap;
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

    private TextView panelHeader(String title) {
        TextView t = Ui.bold(act, title, Ui.TABLE_HEAD, 11f);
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

    private LinearLayout fieldBlock(String label, View field) {
        LinearLayout c = Ui.col(act);
        c.addView(Ui.label(act, label, Ui.TEXT_SECONDARY, 12f), Ui.matchWidth());
        LinearLayout.LayoutParams flp = Ui.matchWidth();
        flp.topMargin = Ui.dp(4);
        c.addView(field, flp);
        return c;
    }

    private CheckBox checkbox(String label, boolean checked, Consumer<Boolean> onChange) {
        CheckBox c = new CheckBox(act);
        c.setText(label);
        c.setTextColor(Ui.TEXT_SECONDARY);
        c.setTextSize(Ui.sp(11.5f));
        c.setButtonTintList(ColorStateList.valueOf(Ui.ACCENT_SOFT));
        c.setPadding(0, 0, 0, 0);
        c.setMinimumWidth(0);
        c.setMinHeight(Ui.dp(28));
        c.setChecked(checked);
        c.setOnCheckedChangeListener((view, v) -> onChange.accept(v));
        return c;
    }

    private LinearLayout checkboxRow(CheckBox... boxes) {
        LinearLayout row = Ui.row(act);
        row.setGravity(Gravity.TOP | Gravity.START);
        for (CheckBox box : boxes) {
            box.setMaxLines(2);
            row.addView(box, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        }
        return row;
    }

    private LinearLayout.LayoutParams toggleRowLp() {
        LinearLayout.LayoutParams lp = Ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.gravity = Gravity.START;
        return lp;
    }

    private void addCheckboxRow(CheckBox... boxes) {
        contentCard.addView(checkboxRow(boxes), toggleRowLp());
    }

    private void addCheckboxRow(LinearLayout parent, CheckBox... boxes) {
        parent.addView(checkboxRow(boxes), toggleRowLp());
    }

    private void addBlock(View block, int bottomGapDp) {
        contentCard.addView(block, Ui.matchWidth());
        if (bottomGapDp > 0) contentCard.addView(spaceY(bottomGapDp));
    }

    private void push() {
        int idx = act.selectedBot();
        if (idx >= 0) {
            act.pushAutomationDiff(idx, baseDraft, draft);
            baseDraft = draft.copy();
        }
    }

    private String activeModuleName() {
        if (draft.rotationEnabled) return "Rotation";
        if (draft.autoFarm) return "PNB";
        if (draft.moveEnabled) return "Move";
        if (draft.bfIdEnabled) return "BF ID";
        if (draft.spamEnabled) return "Spam";
        if (draft.plantEnabled) return "Plant";
        if (draft.harvestEnabled) return "Harvest";
        if (draft.geigerEnabled) return "Geiger";
        if (draft.ghostEnabled) return "Ghost";
        return null;
    }

    private boolean canEnableModule(String self, boolean currentlyOn) {
        if (currentlyOn) return true;
        String other = activeModuleName();
        if (other != null && !other.equals(self)) {
            act.toast("Turn off " + other + " first");
            return false;
        }
        return true;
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
        addCheckboxRow(checkbox("Enable Rotation", draft.rotationEnabled, v -> {
            if (v && !canEnableModule("Rotation", draft.rotationEnabled)) {
                rebuildContent();
                return;
            }
            draft.rotationEnabled = v;
            push();
        }));
        contentCard.addView(spaceY(10));

        EditText world = Ui.inputValue(act, "World:ID", draft.rotationWorld);
        Ui.bindText(world, s -> {
            draft.rotationWorld = s.trim();
            push();
        });
        addBlock(fieldBlock("World", world), 8);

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
        addBlock(treeRow, 8);

        EditText maxBlockField = Ui.intFieldLabeled(act, "", draft.rotationMaxBlock, v -> {
            draft.rotationMaxBlock = clamp(v, 1, 5000);
            push();
        });
        addBlock(fieldBlock("Max Block", maxBlockField), 10);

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

    private void buildPnb() {
        addCheckboxRow(
                checkbox("Enable", draft.autoFarm, v -> {
                    if (v && !canEnableModule("PNB", draft.autoFarm)) {
                        rebuildContent();
                        return;
                    }
                    draft.autoFarm = v;
                    push();
                }),
                checkbox("Auto Place", draft.put, v -> {
                    draft.put = v;
                    push();
                }),
                checkbox("Auto Break", draft.breakBlocks, v -> {
                    draft.breakBlocks = v;
                    push();
                }),
                checkbox("Auto Collect", draft.autoCollect, v -> {
                    draft.autoCollect = v;
                    push();
                }),
                checkbox("No Gem", draft.antiTakeGems, v -> {
                    draft.antiTakeGems = v;
                    push();
                }),
                checkbox("Anti Take Items", draft.antiTakeItems, v -> {
                    draft.antiTakeItems = v;
                    push();
                    rebuildContent();
                }));
        contentCard.addView(spaceY(10));
        if (draft.antiTakeItems) {
            EditText skipIds = Ui.inputValue(act, "Item IDs (comma)", draft.antiTakeItemIds);
            Ui.bindText(skipIds, s -> {
                draft.antiTakeItemIds = s.trim();
                push();
            });
            addBlock(fieldBlock("Anti Take Item IDs", skipIds), 10);
        }

        LinearLayout mid = Ui.row(act);
        mid.setGravity(Gravity.TOP);
        final int midCardH = 176;

        LinearLayout leftCard = Ui.cardInset(act);
        EditText itemField = Ui.intFieldLabeled(act, "", draft.itemId, v -> {
            draft.itemId = Math.max(0, v);
            push();
        });
        leftCard.addView(fieldBlock("Items ID", itemField), Ui.matchWidth());
        leftCard.addView(spaceY(6));
        EditText rangeField = Ui.intFieldLabeled(act, "", clamp(draft.collectRadius, 1, 20), v -> {
            draft.collectRadius = clamp(v, 1, 20);
            push();
        });
        leftCard.addView(fieldBlock("Collect Range", rangeField), Ui.matchWidth());
        mid.addView(leftCard, Ui.lp(0, Ui.dp(midCardH), 1f));

        LinearLayout gridCard = Ui.cardInset(act);
        gridCard.addView(Ui.label(act, "Pattern PNB", Ui.TEXT_SECONDARY, 11.5f));
        final int boxSize = 24;
        final int gap = 4;
        LinearLayout gridWrap = Ui.col(act);
        gridWrap.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams glp = Ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f);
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
        LinearLayout.LayoutParams gclp = Ui.lp(0, Ui.dp(midCardH), 1f);
        gclp.leftMargin = Ui.dp(10);
        mid.addView(gridCard, gclp);
        contentCard.addView(mid, Ui.matchWidth());
        contentCard.addView(spaceY(10));

        LinearLayout storageCard = Ui.cardInset(act);
        EditText seedStorage = Ui.inputValue(act, "Seed Storage [optional]", draft.pnbSeedStorage);
        Ui.bindText(seedStorage, s -> {
            draft.pnbSeedStorage = s.trim();
            push();
        });
        storageCard.addView(seedStorage, Ui.matchWidth());

        LinearLayout posRow = Ui.row(act);
        EditText posX = Ui.intFieldLabeled(act, "X", draft.pnbPosX, v -> {
            draft.pnbPosX = v;
            push();
        });
        posRow.addView(fieldBlock("Position X", posX), Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        EditText posY = Ui.intFieldLabeled(act, "Y", draft.pnbPosY, v -> {
            draft.pnbPosY = v;
            push();
        });
        LinearLayout.LayoutParams pylp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        pylp.leftMargin = Ui.dp(8);
        posRow.addView(fieldBlock("Position Y", posY), pylp);
        LinearLayout.LayoutParams prlp = Ui.matchWidth();
        prlp.topMargin = Ui.dp(6);
        storageCard.addView(posRow, prlp);
        addBlock(storageCard, 10);

        contentCard.addView(panelHeader("Delays"));
        LinearLayout rowA = Ui.row(act);
        rowA.addView(Ui.labeledSeek(act, "Punch Delay ms", 50, 750, clamp(draft.punchDelayMs, 50, 750), v -> {
            draft.punchDelayMs = v;
            push();
        }), Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        LinearLayout.LayoutParams pa = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        pa.leftMargin = Ui.dp(10);
        rowA.addView(Ui.labeledSeek(act, "Place Delay ms", 50, 750, clamp(draft.placeDelayMs, 50, 750), v -> {
            draft.placeDelayMs = v;
            push();
        }), pa);
        contentCard.addView(rowA, Ui.matchWidth());
        contentCard.addView(spaceY(6));

        contentCard.addView(Ui.labeledSeek(act, "Collect Delay ms", 50, 1000, clamp(draft.collectDelayMs, 50, 1000), v -> {
            draft.collectDelayMs = v;
            push();
        }), Ui.matchWidth());
    }

    private int parseOr(EditText field, int fallback) {
        try {
            String t = field.getText().toString().trim();
            return t.isEmpty() ? fallback : Integer.parseInt(t);
        } catch (Exception e) {
            return fallback;
        }
    }

    private void paintCell(TextView cell, boolean on) {
        cell.setBackground(Ui.shape(on ? Ui.ACCENT_DEEP : Ui.INSET, 6f, on ? Ui.ACCENT : Ui.BORDER_SOFT, 1f));
    }

    private void buildMove() {
        addCheckboxRow(
                checkbox("Enable", draft.moveEnabled, v -> {
                    if (v && !canEnableModule("Move", draft.moveEnabled)) {
                        rebuildContent();
                        return;
                    }
                    draft.moveEnabled = v;
                    push();
                }),

                checkbox("Restock", draft.moveRestock, v -> {
                    draft.moveRestock = v;
                    push();
                }),
                checkbox("Per Item", movePerItem, v -> movePerItem = v),
                checkbox("Vertical", draft.moveDropMode == 0, v -> {
                    if (draft.moveDropMode != 2) {
                        draft.moveDropMode = v ? 0 : 1;
                        push();
                    }
                }));
        contentCard.addView(spaceY(10));

        contentCard.addView(panelHeader("Item"));
        EditText item = Ui.intFieldLabeled(act, "", draft.moveItemId, v -> {
            draft.moveItemId = clamp(v, 0, 100000);
            push();
        });
        addBlock(fieldBlock("Item ID", item), 6);

        EditText price = Ui.inputValue(act, "Price", moveItemPrice);
        Ui.bindText(price, s -> moveItemPrice = s.trim());
        addBlock(fieldBlock("Item Price", price), 6);

        EditText buy = Ui.inputValue(act, "Buy price", moveBuyPrice);
        Ui.bindText(buy, s -> moveBuyPrice = s.trim());
        addBlock(fieldBlock("Item Buy Price", buy), 6);

        EditText input = Ui.inputValue(act, "Input World [Required]", draft.moveInputWorld);
        Ui.bindText(input, s -> {
            draft.moveInputWorld = s.trim();
            push();
        });
        addBlock(fieldBlock("Input World", input), 6);

        EditText output = Ui.inputValue(act, "Output World [Required]", draft.moveOutputWorld);
        Ui.bindText(output, s -> {
            draft.moveOutputWorld = s.trim();
            push();
        });
        addBlock(fieldBlock("Output World", output), 10);

        contentCard.addView(panelHeader("Delay"));
        contentCard.addView(Ui.labeledSeek(act, "Step Delay ms", 50, 1000, clamp(draft.moveStepDelayMs, 50, 1000), v -> {
            draft.moveStepDelayMs = v;
            push();
        }), Ui.matchWidth());
    }

    private void buildBfId() {
        addCheckboxRow(checkbox("Enable BF ID", draft.bfIdEnabled, v -> {
            if (v && !canEnableModule("BF ID", draft.bfIdEnabled)) {
                rebuildContent();
                return;
            }
            draft.bfIdEnabled = v;
            push();
        }));
        contentCard.addView(spaceY(10));

        EditText world = Ui.inputValue(act, "Target world", draft.bfIdWorld);
        Ui.bindText(world, s -> {
            draft.bfIdWorld = s.trim();
            push();
        });
        addBlock(fieldBlock("World", world), 6);

        EditText webhook = Ui.inputValue(act, "https://discord.com/api/webhooks/...", draft.bfIdWebhook);
        Ui.bindText(webhook, s -> {
            draft.bfIdWebhook = s.trim();
            push();
        });
        addBlock(fieldBlock("Webhook", webhook), 6);

        EditText wordlist = Ui.inputValue(act, "URL wordlist (empty = default)", draft.bfIdWordlist);
        Ui.bindText(wordlist, s -> {
            draft.bfIdWordlist = s.trim();
            push();
        });
        addBlock(fieldBlock("Wordlist", wordlist), 10);

        contentCard.addView(panelHeader("Status"));
        bfStatusView = Ui.text(act, "Status: idle", 11.5f, Ui.TEXT_SECONDARY, false);
        bfStatusView.setBackground(Ui.shape(Ui.INSET, 6f, Ui.BORDER_SOFT, 1f));
        bfStatusView.setPadding(Ui.dp(9), Ui.dp(7), Ui.dp(9), Ui.dp(7));
        contentCard.addView(bfStatusView, Ui.matchWidth());
    }

    private void buildPlant() {
        buildPlantHarvest(false);
    }

    private void buildHarvest() {
        buildPlantHarvest(true);
    }

    private void buildPlantHarvest(boolean harvest) {
        final boolean enabled = harvest ? draft.harvestEnabled : draft.plantEnabled;
        LinearLayout toggles = Ui.cardInset(act);
        if (harvest) {
            addCheckboxRow(toggles,
                    checkbox("Enable", enabled, v -> {
                        if (v && !canEnableModule("Harvest", draft.harvestEnabled)) {
                            rebuildContent();
                            return;
                        }
                        draft.harvestEnabled = v;
                        push();
                    }),
                    checkbox("Trash", draft.harvestTrash, v -> {
                        draft.harvestTrash = v;
                        push();
                    }),
                    checkbox("Use Fuel", draft.harvestUseFuel, v -> {
                        draft.harvestUseFuel = v;
                        push();
                    }),
                    checkbox("Harvest Only", draft.harvestOnly, v -> {
                        draft.harvestOnly = v;
                        push();
                    }));
        } else {
            addCheckboxRow(toggles,
                    checkbox("Enable", enabled, v -> {
                        if (v && !canEnableModule("Plant", draft.plantEnabled)) {
                            rebuildContent();
                            return;
                        }
                        draft.plantEnabled = v;
                        push();
                    }));
        }
        addBlock(toggles, 10);

        EditText storage = Ui.inputValue(act, "Item Storage [Required]",
                harvest ? draft.harvestStorageWorld : draft.plantStorageWorld);
        Ui.bindText(storage, s -> {
            if (harvest) draft.harvestStorageWorld = s.trim();
            else draft.plantStorageWorld = s.trim();
            push();
        });
        addBlock(fieldBlock("Item Storage [Required]", storage), 10);

        contentCard.addView(panelHeader(harvest ? "Harvest Worlds" : "Plant Worlds"), Ui.matchWidth());
        contentCard.addView(gardenTable(harvest), Ui.matchWidth());
        contentCard.addView(spaceY(12));

        contentCard.addView(panelHeader("Delays (ms)"));
        if (harvest) {
            draft.harvestDelayMs = clamp(draft.harvestDelayMs, 250, 1000);
            contentCard.addView(delaySlider("Harvest Delay", draft.harvestDelayMs, v -> {
                draft.harvestDelayMs = clamp(v, 250, 1000);
                push();
            }), Ui.matchWidth());
        } else {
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
        }
    }

    private List<GardenWorld> gardenList(boolean harvest) {
        String key = (harvest ? "h|" : "p|") + currentKey();
        List<GardenWorld> list = gardenWorlds.get(key);
        if (list != null) return list;
        list = new ArrayList<>();
        String multi = harvest ? draft.harvestWorlds : draft.plantWorlds;
        if (multi != null && !multi.trim().isEmpty()) {
            for (String entry : multi.split(";")) {
                String[] cols = entry.split("[|]", -1);
                if (cols.length < 1 || cols[0].trim().isEmpty()) continue;
                String door = cols.length > 1 ? cols[1].trim() : "";
                int seed = 3;
                if (cols.length > 2) {
                    try { seed = Integer.parseInt(cols[2].trim()); } catch (Exception ignored) {}
                }
                list.add(new GardenWorld(cols[0].trim(), door, clamp(seed, 1, 50000)));
            }
        } else {
            String raw = harvest ? draft.harvestWorld : draft.plantWorld;
            int seed = harvest ? draft.harvestTreeId : draft.plantSeedId;
            String[] parts = splitWorld(raw);
            if (!parts[0].isEmpty()) list.add(new GardenWorld(parts[0], parts[1], clamp(seed, 1, 50000)));
        }
        gardenWorlds.put(key, list);
        return list;
    }

    private void syncGardenToDraft(boolean harvest) {
        List<GardenWorld> list = gardenList(harvest);
        String target = "";
        int seed = harvest ? draft.harvestTreeId : draft.plantSeedId;
        if (!list.isEmpty()) {
            GardenWorld w = list.get(0);
            target = w.world + (w.door.isEmpty() ? "" : ":" + w.door);
            seed = clamp(w.seed, 1, 50000);
        }
        StringBuilder sb = new StringBuilder();
        for (GardenWorld w : list) {
            if (sb.length() > 0) sb.append(';');
            sb.append(w.world).append('|').append(w.door).append('|').append(w.seed);
        }
        if (harvest) {
            draft.harvestWorld = target;
            draft.harvestTreeId = seed;
            draft.harvestWorlds = sb.toString();
        } else {
            draft.plantWorld = target;
            draft.plantSeedId = seed;
            draft.plantWorlds = sb.toString();
        }
        push();
    }

    private static boolean digitsOnly(String s) {
        if (s == null || s.isEmpty()) return false;
        for (int i = 0; i < s.length(); ++i) {
            char c = s.charAt(i);
            if (c < '0' || c > '9') return false;
        }
        return true;
    }

    private void addGardenWorld(boolean harvest, String token) {
        String[] parts = token.trim().split("[:|]", -1);
        String world = parts.length > 0 ? parts[0].trim() : "";
        if (world.isEmpty()) {
            act.toast("World is required");
            return;
        }
        String door = parts.length > 1 ? parts[1].trim() : "";
        String seedRaw = parts.length > 2 ? parts[2].trim() : "";
        if (!digitsOnly(seedRaw)) {
            act.toast("Seed ID is required and must be numbers only");
            return;
        }
        int seed = 0;
        try {
            seed = Integer.parseInt(seedRaw);
        } catch (Exception ignored) {
        }
        if (seed < 1 || seed > 50000) {
            act.toast("Invalid Seed ID");
            return;
        }
        List<GardenWorld> list = gardenList(harvest);
        for (GardenWorld g : list) {
            if (g.world.equalsIgnoreCase(world)) {
                act.toast("World already exists");
                return;
            }
        }
        list.add(new GardenWorld(world, door, seed));
        syncGardenToDraft(harvest);
        rebuildContent();
        act.toast("Added " + world);
    }

    private LinearLayout gardenTable(boolean harvest) {
        List<GardenWorld> list = gardenList(harvest);
        boolean enabled = harvest ? draft.harvestEnabled : draft.plantEnabled;
        LinearLayout card = Ui.cardInset(act);
        LinearLayout head = Ui.row(act);
        addCell(head, "World Name", 1.7f, true);
        addCell(head, "Door ID", 0.9f, true);
        addCell(head, "Seed ID", 0.9f, true);
        addCell(head, "Status", 1f, true);
        card.addView(insertField("World:ID:SeedID", token -> addGardenWorld(harvest, token)), Ui.matchWidth());
        card.addView(spaceY(6));
        head.addView(new View(act), Ui.lp(Ui.dp(18), 1));
        card.addView(head, Ui.matchWidth());
        card.addView(Ui.divider(act), Ui.matchWidth());
        if (list.isEmpty()) {
            TextView empty = Ui.hint(act, "Belum ada world.");
            LinearLayout.LayoutParams elp = Ui.matchWidth();
            elp.topMargin = Ui.dp(8);
            elp.bottomMargin = Ui.dp(4);
            card.addView(empty, elp);
        } else {
            for (int i = 0; i < list.size(); ++i) {
                final int index = i;
                final GardenWorld gw = list.get(i);
                LinearLayout row = Ui.row(act);
                row.setPadding(Ui.dp(8), 0, Ui.dp(8), 0);
                row.setBackground(Ui.shape(Ui.PANEL2, 8f, Ui.BORDER, 1f));
                row.setClickable(true);
                addCell(row, gw.world, 1.7f, false);
                addCell(row, gw.door.isEmpty() ? "-" : gw.door, 0.9f, false);
                addCell(row, String.valueOf(gw.seed), 0.9f, false);
                String st = worldStatus(harvest, gw.world, enabled);
                TextView status = addCell(row, st, 1f, false);
                if (st.equals("Planting") || st.equals("Harvesting")) status.setTextColor(Ui.SUCCESS);
                TextView remove = Ui.text(act, "x", 11f, Ui.TABLE_TEXT2, true);
                remove.setPadding(Ui.dp(4), Ui.dp(4), Ui.dp(4), Ui.dp(4));
                remove.setClickable(true);
                remove.setOnClickListener(v -> {
                    list.remove(index);
                    syncGardenToDraft(harvest);
                    rebuildContent();
                });
                row.addView(remove, Ui.lp(Ui.dp(18), ViewGroup.LayoutParams.WRAP_CONTENT));
                row.setOnClickListener(v -> showGardenWorldDialog(harvest, index));
                LinearLayout.LayoutParams rlp = Ui.matchWidth();
                if (index > 0) rlp.topMargin = Ui.dp(4);
                card.addView(row, rlp);
            }
        }
        return card;
    }

    private void showGardenWorldDialog(boolean harvest, int editIndex) {
        List<GardenWorld> list = gardenList(harvest);
        final GardenWorld existing = (editIndex >= 0 && editIndex < list.size()) ? list.get(editIndex) : null;
        final int fallbackSeed = existing == null ? 3 : existing.seed;

        LinearLayout box = Ui.col(act);
        box.setPadding(Ui.dp(16), Ui.dp(8), Ui.dp(16), Ui.dp(12));
        EditText world = Ui.inputValue(act, "World Name", existing == null ? "" : existing.world);
        box.addView(fieldBlock("World Name", world), Ui.matchWidth());
        box.addView(spaceY(8));
        EditText door = Ui.inputValue(act, "Door ID", existing == null ? "" : existing.door);
        box.addView(fieldBlock("Door ID", door), Ui.matchWidth());
        box.addView(spaceY(8));
        EditText seed = Ui.numberInput(act, "Seed ID", fallbackSeed);
        box.addView(fieldBlock("Seed ID", seed), Ui.matchWidth());

        TextView save = Ui.button(act, editIndex >= 0 ? "Save World" : "Add World", true, false);
        LinearLayout.LayoutParams slp = Ui.matchWidth();
        slp.topMargin = Ui.dp(12);
        box.addView(save, slp);

        AlertDialog dialog = Ui.dialog(act, editIndex >= 0 ? "Edit World" : "Add World", box);
        save.setOnClickListener(v -> {
            String w = world.getText().toString().trim();
            if (w.isEmpty()) {
                act.toast("World Name is required");
                return;
            }
            String d = door.getText().toString().trim();
            String seedRaw = seed.getText().toString().trim();
            if (!digitsOnly(seedRaw)) {
                act.toast("Seed ID is required and must be numbers only");
                return;
            }
            int s = clamp(parseOr(seed, fallbackSeed), 1, 50000);
            if (editIndex >= 0 && editIndex < list.size()) list.set(editIndex, new GardenWorld(w, d, s));
            else list.add(new GardenWorld(w, d, s));
            dialog.dismiss();
            syncGardenToDraft(harvest);
            rebuildContent();
        });
        dialog.show();
    }

    private TextView addCell(LinearLayout row, String text, float weight, boolean header) {
        TextView t = Ui.text(act, text, 11f, header ? Ui.TABLE_HEAD : Ui.TABLE_TEXT, header);
        t.setPadding(Ui.dp(2), Ui.dp(5), Ui.dp(2), Ui.dp(5));
        Ui.singleLine(t);
        row.addView(t, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, weight));
        return t;
    }

    private static String[] splitWorld(String raw) {
        String t = raw == null ? "" : raw.trim();
        int bar = t.indexOf(':');
        if (bar < 0) bar = t.indexOf('|');
        if (bar < 0) return new String[]{t, ""};
        return new String[]{t.substring(0, bar).trim(), t.substring(bar + 1).trim()};
    }

    private static String normalizeWorld(String raw) {
        String t = raw == null ? "" : raw.trim();
        int bar = t.indexOf(':');
        if (bar < 0) bar = t.indexOf('|');
        if (bar >= 0) t = t.substring(0, bar).trim();
        return t;
    }

    private String worldStatus(boolean harvest, String world, boolean enabled) {
        if (!enabled) return "Idle";
        String name = normalizeWorld(world);
        if (name.isEmpty()) return "Idle";
        int idx = act.selectedBot();
        String current = idx >= 0 && idx < act.snap.bots.size() ? act.snap.bots.get(idx).world : "";
        String curName = normalizeWorld(current);
        if (!curName.isEmpty() && name.equalsIgnoreCase(curName)) return harvest ? "Harvesting" : "Planting";
        return "Pending";
    }

    private void buildGeiger() {
        LinearLayout toggles = Ui.cardInset(act);
        addCheckboxRow(toggles,
                checkbox("Enable", draft.geigerEnabled, v -> {
                    if (v && !canEnableModule("Geiger", draft.geigerEnabled)) {
                        rebuildContent();
                        return;
                    }
                    draft.geigerEnabled = v;
                    push();
                }));
        addBlock(toggles, 10);

        LinearLayout cols = Ui.row(act);
        cols.setGravity(Gravity.TOP);
        LinearLayout left = Ui.col(act);
        left.addView(worldTableCard("Geiger Worlds", draft.geigerHuntWorlds, token -> {
            draft.geigerHuntWorlds = removeCsv(draft.geigerHuntWorlds, token);
            push();
            rebuildContent();
        }, token -> {
            draft.geigerHuntWorlds = appendCsv(draft.geigerHuntWorlds, token);
            push();
            rebuildContent();
        }), Ui.matchWidth());
        cols.addView(left, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        LinearLayout right = Ui.col(act);
        right.addView(worldTableCard("Storage Worlds", draft.geigerDepotWorlds, token -> {
            draft.geigerDepotWorlds = removeCsv(draft.geigerDepotWorlds, token);
            push();
            rebuildContent();
        }, token -> {
            draft.geigerDepotWorlds = appendCsv(draft.geigerDepotWorlds, token);
            push();
            rebuildContent();
        }), Ui.matchWidth());
        LinearLayout.LayoutParams rlp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        rlp.leftMargin = Ui.dp(10);
        cols.addView(right, rlp);
        contentCard.addView(cols, Ui.matchWidth());
        contentCard.addView(spaceY(10));

        EditText pickup = Ui.inputValue(act, "Storage Pickup [Optional]", draft.geigerPickupWorlds);
        Ui.bindText(pickup, s -> {
            draft.geigerPickupWorlds = s.trim();
            push();
        });
        addBlock(fieldBlock("Storage Pickup [Optional]", pickup), 6);

        EditText hook = Ui.inputValue(act, "https://discord.com/api/webhooks/...", draft.geigerWebhook);
        Ui.bindText(hook, s -> {
            draft.geigerWebhook = s.trim();
            push();
        });
        addBlock(fieldBlock("Discord Webhook", hook), 6);
        contentCard.addView(Ui.hint(act, "Informasi hasil Geiger dikirim ke webhook ini."), Ui.matchWidth());
    }

    private void buildGhost() {
        LinearLayout toggles = Ui.cardInset(act);
        addCheckboxRow(toggles,
                checkbox("Enable", draft.ghostEnabled, v -> {
                    if (v && !canEnableModule("Ghost", draft.ghostEnabled)) {
                        rebuildContent();
                        return;
                    }
                    draft.ghostEnabled = v;
                    push();
                }));
        addBlock(toggles, 10);

        EditText jarWorld = Ui.inputValue(act, "World Ghost Jar", draft.ghostJarWorld);
        Ui.bindText(jarWorld, s -> {
            draft.ghostJarWorld = s.trim();
            push();
        });
        addBlock(fieldBlock("World Ghost Jar", jarWorld), 10);

        LinearLayout cols = Ui.row(act);
        cols.setGravity(Gravity.TOP);
        LinearLayout left = Ui.col(act);
        left.addView(worldTableCard("Ghost Worlds", draft.ghostWorld, token -> {
            draft.ghostWorld = removeCsv(draft.ghostWorld, token);
            push();
            rebuildContent();
        }, token -> {
            draft.ghostWorld = appendCsv(draft.ghostWorld, token);
            push();
            rebuildContent();
        }), Ui.matchWidth());
        cols.addView(left, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        LinearLayout right = Ui.col(act);
        right.addView(worldTableCard("Storage Worlds", draft.ghostStorageWorld, token -> {
            draft.ghostStorageWorld = removeCsv(draft.ghostStorageWorld, token);
            push();
            rebuildContent();
        }, token -> {
            draft.ghostStorageWorld = appendCsv(draft.ghostStorageWorld, token);
            push();
            rebuildContent();
        }), Ui.matchWidth());
        LinearLayout.LayoutParams rlp = Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        rlp.leftMargin = Ui.dp(10);
        cols.addView(right, rlp);
        contentCard.addView(cols, Ui.matchWidth());
        contentCard.addView(spaceY(10));
    }

    private LinearLayout worldTableCard(String title, String csv,
                                        Consumer<String> onRemove, Consumer<String> onAdd) {
        LinearLayout card = Ui.cardInset(act);
        card.addView(Ui.label(act, title, Ui.TABLE_HEAD, 11.5f), Ui.matchWidth());
        card.addView(spaceY(4));
        card.addView(insertField("World Name", onAdd), Ui.matchWidth());
        card.addView(spaceY(6));
        LinearLayout head = Ui.row(act);
        head.setPadding(0, Ui.dp(6), 0, Ui.dp(2));
        addCell(head, "World Name", 1f, true);
        head.addView(new View(act), Ui.lp(Ui.dp(16), 1));
        card.addView(head, Ui.matchWidth());
        card.addView(Ui.divider(act), Ui.matchWidth());
        List<String> items = parseCsv(csv);
        if (items.isEmpty()) {
            TextView empty = Ui.hint(act, "Belum ada world.");
            LinearLayout.LayoutParams elp = Ui.matchWidth();
            elp.topMargin = Ui.dp(8);
            elp.bottomMargin = Ui.dp(4);
            card.addView(empty, elp);
        } else {
            for (int i = 0; i < items.size(); ++i) {
                String token = items.get(i);
                LinearLayout row = Ui.row(act);
                row.setPadding(Ui.dp(8), 0, Ui.dp(8), 0);
                row.setBackground(Ui.shape(Ui.PANEL2, 8f, Ui.BORDER, 1f));
                addCell(row, token, 1f, false);
                TextView remove = Ui.text(act, "x", 11f, Ui.TABLE_TEXT2, true);
                remove.setPadding(Ui.dp(4), Ui.dp(4), Ui.dp(4), Ui.dp(4));
                remove.setClickable(true);
                remove.setOnClickListener(v -> onRemove.accept(token));
                row.addView(remove, Ui.lp(Ui.dp(16), ViewGroup.LayoutParams.WRAP_CONTENT));
                LinearLayout.LayoutParams rlp = Ui.matchWidth();
                if (i > 0) rlp.topMargin = Ui.dp(4);
                card.addView(row, rlp);
            }
        }
        return card;
    }

    private LinearLayout insertField(String hint, Consumer<String> onAdd) {
        LinearLayout block = Ui.col(act);
        LinearLayout row = Ui.row(act);
        EditText input = Ui.input(act, hint);
        row.addView(input, Ui.lp(0, Ui.dp(32), 1f));
        TextView add = Ui.button(act, "Add", true, false);
        LinearLayout.LayoutParams alp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, Ui.dp(32));
        alp.leftMargin = Ui.dp(6);
        row.addView(add, alp);
        Runnable submit = () -> {
            String token = input.getText().toString().trim();
            if (token.isEmpty()) return;
            input.setText("");
            onAdd.accept(token);
        };
        add.setOnClickListener(v -> submit.run());
        input.setImeOptions(EditorInfo.IME_ACTION_DONE);
        input.setOnEditorActionListener((v, actionId, event) -> {
            boolean enterKey = event != null &&
                    (event.getKeyCode() == KeyEvent.KEYCODE_ENTER || event.getKeyCode() == KeyEvent.KEYCODE_NUMPAD_ENTER);
            boolean enter = enterKey && (event.getAction() == KeyEvent.ACTION_DOWN ||
                    event.getAction() == KeyEvent.ACTION_UP);
            if (actionId == EditorInfo.IME_ACTION_DONE || actionId == EditorInfo.IME_ACTION_GO || enter) {
                submit.run();
                return true;
            }
            return false;
        });
        LinearLayout.LayoutParams rlp = Ui.matchWidth();
        rlp.topMargin = Ui.dp(4);
        block.addView(row, rlp);
        return block;
    }

    private List<String> parseCsv(String csv) {
        List<String> out = new ArrayList<>();
        if (csv == null) return out;
        for (String part : csv.split("[,;\\n\\r]+")) {
            String t = part.trim();
            if (!t.isEmpty() && !out.contains(t)) out.add(t);
        }
        return out;
    }

    private String joinCsv(List<String> items) {
        StringBuilder sb = new StringBuilder();
        for (String item : items) {
            if (sb.length() > 0) sb.append(", ");
            sb.append(item);
        }
        return sb.toString();
    }

    private String appendCsv(String csv, String token) {
        List<String> items = parseCsv(csv);
        for (String part : token.split("[,;\\n\\r]+")) {
            String t = part.trim();
            if (!t.isEmpty() && !items.contains(t)) items.add(t);
        }
        return joinCsv(items);
    }

    private String removeCsv(String csv, String token) {
        List<String> items = parseCsv(csv);
        items.remove(token);
        return joinCsv(items);
    }

    private void buildSpam() {
        addCheckboxRow(checkbox("Enable Spam", draft.spamEnabled, v -> {
            if (v && !canEnableModule("Spam", draft.spamEnabled)) {
                rebuildContent();
                return;
            }
            draft.spamEnabled = v;
            push();
        }));
        contentCard.addView(spaceY(10));
        contentCard.addView(Ui.labeledSeek(act, "Spam Delay ms", 200, 10000, clamp(draft.spamDelayMs, 200, 10000), v -> {
            draft.spamDelayMs = v;
            push();
        }), Ui.matchWidth());
        contentCard.addView(spaceY(10));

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
            addBlock(fieldBlock("Text " + (i + 1), e), 6);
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
