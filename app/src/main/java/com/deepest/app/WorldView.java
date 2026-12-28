package com.deepest.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.View;
import android.view.ViewGroup;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;

public class WorldView extends LinearLayout {
    private static final String[] MAP_LAYERS = {
            "Minimap", "NPC", "Local", "Block", "Background", "Bedrock", "Drop"
    };
    private static final int L_MINIMAP = 0;
    private static final int L_NPC = 1;
    private static final int L_LOCAL = 2;
    private static final int L_BLOCK = 3;
    private static final int L_BACKGROUND = 4;
    private static final int L_BEDROCK = 5;
    private static final int L_DROP = 6;

    private final MainActivity act;
    private final boolean[] layers = {true, true, true, true, true, true, true};
    private final TextView[] layerBtns = new TextView[MAP_LAYERS.length];
    private final MapCanvas canvas;
    private final TextView info;
    private final TextView stats;
    private final TextView legend;

    public WorldView(MainActivity act) {
        super(act);
        this.act = act;
        setOrientation(VERTICAL);
        setBackgroundColor(Ui.PANEL2);
        setPadding(Ui.dp(12), Ui.dp(12), Ui.dp(12), Ui.dp(12));

        canvas = new MapCanvas(act, layers);

        LinearLayout head = Ui.row(act);
        TextView title = Ui.bold(act, "World map", Ui.MUTED, 11f);
        head.addView(title, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        stats = Ui.text(act, "", 10.5f, Ui.MUTED, false);
        stats.setTypeface(android.graphics.Typeface.MONOSPACE);
        Ui.singleLine(stats);
        head.addView(stats);
        addView(head, Ui.matchWidth());

        info = Ui.text(act, "No map data", 11.5f, Ui.TEXT_SECONDARY, false);
        Ui.singleLine(info);
        LinearLayout.LayoutParams ilp = Ui.matchWidth();
        ilp.topMargin = Ui.dp(4);
        addView(info, ilp);

        HorizontalScrollView toggleScroll = new HorizontalScrollView(act);
        toggleScroll.setHorizontalScrollBarEnabled(false);
        LinearLayout toggleRow = Ui.row(act);
        for (int i = 0; i < MAP_LAYERS.length; ++i) {
            final int idx = i;
            TextView b = Ui.button(act, MAP_LAYERS[i], false, false);
            b.setTextSize(10.5f);
            b.setPadding(Ui.dp(8), Ui.dp(4), Ui.dp(8), Ui.dp(4));
            b.setMinimumHeight(0);
            b.setMinimumWidth(0);
            b.setSingleLine(true);
            b.setOnClickListener(v -> {
                layers[idx] = !layers[idx];
                styleLayerButtons();
                canvas.invalidate();
            });
            layerBtns[i] = b;
            LinearLayout.LayoutParams blp = Ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT);
            if (i > 0) blp.leftMargin = Ui.dp(4);
            toggleRow.addView(b, blp);
        }
        toggleScroll.addView(toggleRow, new HorizontalScrollView.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        LinearLayout.LayoutParams tlp = Ui.matchWidth();
        tlp.topMargin = Ui.dp(8);
        addView(toggleScroll, tlp);

        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f);
        clp.topMargin = Ui.dp(8);
        addView(canvas, clp);

        legend = Ui.text(act,
                "BG  \u00B7  Tree  \u00B7  Block  \u00B7  Bedrock  \u00B7  Other  \u00B7  Drop  \u00B7  Player  \u00B7  NPC  \u00B7  You",
                10f, Ui.MUTED, false);
        legend.setPadding(0, Ui.dp(8), 0, 0);
        Ui.singleLine(legend);
        addView(legend, Ui.matchWidth());
        styleLayerButtons();
    }

    private void styleLayerButtons() {
        for (int i = 0; i < layerBtns.length; ++i) {
            boolean on = layers[i];
            TextView b = layerBtns[i];
            if (b == null) continue;
            b.setBackground(Ui.pressable(
                    on ? Ui.ROW_ACTIVE : Ui.INSET,
                    on ? Ui.HOVER : Ui.HOVER,
                    8f, on ? Ui.BORDER_SOFT : Ui.BORDER, 1f));
            b.setTextColor(on ? Ui.TEXT : Ui.MUTED);
        }
    }

    public void refresh() {
        int idx = act.selectedBot();
        if (idx < 0 || idx >= act.snap.bots.size()) {
            info.setText("No bot selected");
            stats.setText("");
            canvas.setMap(null, false, 0, 0);
            return;
        }
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        String worldText = b.worldLabel();
        String posText = b.hasPos ? "(" + b.tileX + ", " + b.tileY + ")" : "-";
        int seedId = b.automation != null ? b.automation.rotationSeedId : 0;
        int blockId = seedId > 1 ? seedId - 1 : 0;
        boolean hasMap = b.inWorld && b.worldW > 0 && b.worldH > 0 && b.tiles != null && b.tiles.length >= b.worldW * b.worldH;
        if (!b.inWorld) {
            info.setText("not in world");
        } else if (hasMap) {
            info.setText(worldText + "  \u00B7  " + b.worldW + "x" + b.worldH + "  \u00B7  you " + posText);
        } else {
            info.setText(worldText + "  \u00B7  waiting for map data...");
        }
        int blocks = 0, seeds = 0, ready = 0;
        for (Snapshot.InvItem it : b.inventory) {
            if (it.id == blockId) blocks = it.count;
            if (it.id == seedId) seeds = it.count;
        }
        if (hasMap && seedId > 0) {
            for (int t : b.tiles) if (t == seedId) ++ready;
        }
        stats.setText("drops " + b.drops.size() + "  \u00B7  blocks " + blocks + "  \u00B7  seeds " + seeds +
                (seedId > 0 ? "  \u00B7  trees " + ready : ""));
        canvas.setMap(hasMap ? b : null, hasMap, blockId, seedId);
    }

    private static final class MapCanvas extends View {
        private static final int C_EMPTY = 0xFF060A10;
        private static final int C_GRID = 0xFF0A111A;
        private static final int C_BORDER = 0xFF2A3D52;
        private static final int C_DIRT = 0xFF4E3B2D;
        private static final int C_TREE = 0xFF2C7A50;
        private static final int C_BLOCK = 0xFF6B4A9E;
        private static final int C_DOOR = 0xFFA67F32;
        private static final int C_OTHER = 0xFF3E6090;
        private static final int C_BEDROCK = 0xFFB8C4D0;
        private static final int C_DROP = 0xFFD4C23F;
        private static final int C_PLAYER = 0xFF3E93B8;
        private static final int C_NPC = 0xFF3FA86A;
        private static final int C_LOCAL = 0xFFC4484E;
        private static final int C_LOCAL_BORDER = 0xFFE6EBF0;

        private final boolean[] layers;
        private final Paint paint = new Paint();
        private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF rect = new RectF();
        private Snapshot.BotInfo bot;
        private boolean hasMap;
        private int blockId;
        private int seedId;

        MapCanvas(Context c, boolean[] layers) {
            super(c);
            this.layers = layers;
            setBackgroundColor(Ui.INSET);
            paint.setStyle(Paint.Style.FILL);
            paint.setAntiAlias(false);
            textPaint.setColor(Ui.MUTED);
            textPaint.setTextSize(Ui.sp(12f));
        }

        void setMap(Snapshot.BotInfo bot, boolean hasMap, int blockId, int seedId) {
            this.bot = bot;
            this.hasMap = hasMap;
            this.blockId = blockId;
            this.seedId = seedId;
            invalidate();
        }

        private static int bgColor(int id) {
            int h = id * 0x9E3779B1;
            int r = 34 + ((h >>> 16) & 0x1F);
            int g = 52 + ((h >>> 8) & 0x2F);
            int b = 62 + (h & 0x3F);
            return Color.rgb(r, g, b);
        }

        @Override
        protected void onDraw(Canvas c) {
            super.onDraw(c);
            float vw = getWidth();
            float vh = getHeight();
            if (vw <= 0 || vh <= 0) return;
            if (!layers[L_MINIMAP]) {
                c.drawText("Minimap hidden", Ui.dp(8), vh / 2f, textPaint);
                return;
            }
            if (!hasMap || bot == null || bot.tiles == null || bot.worldW <= 0 || bot.worldH <= 0 ||
                    bot.tiles.length < bot.worldW * bot.worldH) {
                c.drawText("Waiting for map...", Ui.dp(8), vh / 2f, textPaint);
                return;
            }
            int w = bot.worldW;
            int h = bot.worldH;
            int[] tiles = bot.tiles;
            int[] tileBg = bot.tileBg;
            float cell = Math.min(Math.min(vw / (float) w, vh / (float) h), Ui.dp(14f));
            float ox = (vw - cell * w) / 2f;
            float oy = (vh - cell * h) / 2f;
            rect.set(ox, oy, ox + cell * w, oy + cell * h);
            paint.setColor(C_EMPTY);
            c.drawRect(rect, paint);

            if (layers[L_BACKGROUND]) {
                boolean hasBg = tileBg != null && tileBg.length >= w * h;
                for (int y = 0; y < h; ++y) {
                    int row = y * w;
                    float top = oy + y * cell;
                    for (int x = 0; x < w; ++x) {
                        int id = hasBg ? tileBg[row + x] : 0;
                        if (id > 0) {
                            paint.setColor(bgColor(id));
                        } else if (((x + y) & 1) == 0) {
                            paint.setColor(C_GRID);
                        } else {
                            continue;
                        }
                        float l = ox + x * cell;
                        c.drawRect(l, top, l + cell, top + cell, paint);
                    }
                }
            }

            float gap = cell > 4f ? Math.max(0.6f, cell * 0.06f) : 0f;
            for (int y = 0; y < h; ++y) {
                int row = y * w;
                float top = oy + y * cell;
                for (int x = 0; x < w; ++x) {
                    int id = tiles[row + x];
                    if (id == 0) continue;
                    if (id == 8) {
                        if (!layers[L_BEDROCK]) continue;
                        paint.setColor(C_BEDROCK);
                    } else {
                        if (!layers[L_BLOCK]) continue;
                        if (seedId > 0 && id == seedId) {
                            paint.setColor(C_TREE);
                        } else if (blockId > 0 && id == blockId) {
                            paint.setColor(C_BLOCK);
                        } else if (id == 2 || id == 6) {
                            paint.setColor(C_DIRT);
                        } else if (id == 12 || id == 340 || id == 5036) {
                            paint.setColor(C_DOOR);
                        } else {
                            paint.setColor(C_OTHER);
                        }
                    }
                    float l = ox + x * cell;
                    c.drawRect(l, top, l + cell - gap, top + cell - gap, paint);
                }
            }

            if (layers[L_DROP] && bot.drops != null && cell > 1.5f) {
                paint.setColor(C_DROP);
                float s = Math.max(cell * 0.5f, 2f);
                for (Snapshot.DropInfo d : bot.drops) {
                    if (d.x < 0 || d.y < 0 || d.x >= w || d.y >= h) continue;
                    float cx = ox + (d.x + 0.5f) * cell;
                    float cy = oy + (d.y + 0.5f) * cell;
                    c.drawRect(cx - s / 2f, cy - s / 2f, cx + s / 2f, cy + s / 2f, paint);
                }
            }

            if (layers[L_NPC]) {
                if (bot.players != null && cell > 1.5f) {
                    paint.setColor(C_PLAYER);
                    float r = Math.max(cell * 0.3f, 1.5f);
                    for (Snapshot.PlayerInfo p : bot.players) {
                        float fx = (float) Math.floor(p.x) + 0.5f;
                        float fy = (float) Math.floor(p.y) + 0.5f;
                        if (fx < 0f || fy < 0f || fx >= w || fy >= h) continue;
                        c.drawCircle(ox + fx * cell, oy + fy * cell, r, paint);
                    }
                }
                if (bot.npcs != null) {
                    paint.setColor(C_NPC);
                    float s = Math.max(cell * 0.55f, 2f);
                    for (Snapshot.NpcInfo n : bot.npcs) {
                        if (n.x < 0 || n.y < 0 || n.x >= w || n.y >= h) continue;
                        float cx = ox + (n.x + 0.5f) * cell;
                        float cy = oy + (n.y + 0.5f) * cell;
                        c.drawRect(cx - s / 2f, cy - s / 2f, cx + s / 2f, cy + s / 2f, paint);
                    }
                }
            }

            if (layers[L_LOCAL] && bot.hasPos && bot.tileX >= 0 && bot.tileY >= 0 &&
                    bot.tileX < w && bot.tileY < h) {
                float l = ox + bot.tileX * cell;
                float top = oy + bot.tileY * cell;
                paint.setStyle(Paint.Style.FILL);
                paint.setColor(C_LOCAL);
                c.drawRect(l, top, l + cell, top + cell, paint);
                paint.setStyle(Paint.Style.STROKE);
                paint.setStrokeWidth(Math.max(Ui.dp(1.2f), 1f));
                paint.setColor(C_LOCAL_BORDER);
                c.drawRect(l, top, l + cell, top + cell, paint);
                paint.setStyle(Paint.Style.FILL);
            }

            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(1f);
            paint.setColor(C_BORDER);
            c.drawRect(rect, paint);
            paint.setStyle(Paint.Style.FILL);
        }
    }
}
