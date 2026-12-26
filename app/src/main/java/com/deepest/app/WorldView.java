package com.deepest.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.util.List;

public class WorldView extends LinearLayout {
    private final MainActivity act;
    private final MapCanvas canvas;
    private final TextView info;
    private final TextView stats;
    private final TextView legend;

    public WorldView(MainActivity act) {
        super(act);
        this.act = act;
        setOrientation(VERTICAL);
        setBackgroundColor(Ui.PANEL2);
        setPadding(Ui.dp(10), Ui.dp(8), Ui.dp(10), Ui.dp(8));

        LinearLayout head = Ui.row(act);
        TextView title = Ui.bold(act, "WORLD MAP", Ui.MUTED, 10f);
        title.setLetterSpacing(0.08f);
        head.addView(title, Ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        stats = Ui.text(act, "", 11f, Ui.TEXT_SECONDARY, false);
        Ui.singleLine(stats);
        head.addView(stats);
        addView(head, Ui.matchWidth());

        info = Ui.text(act, "No map data", 11.5f, Ui.TEXT_SECONDARY, false);
        Ui.singleLine(info);
        LinearLayout.LayoutParams ilp = Ui.matchWidth();
        ilp.topMargin = Ui.dp(2);
        addView(info, ilp);

        canvas = new MapCanvas(act);
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f);
        clp.topMargin = Ui.dp(6);
        addView(canvas, clp);

        legend = Ui.text(act, "Dirt  \u00B7  Tree  \u00B7  Block  \u00B7  Door  \u00B7  Other  \u00B7  Drop  \u00B7  You", 10f, Ui.MUTED, false);
        legend.setPadding(0, Ui.dp(5), 0, 0);
        Ui.singleLine(legend);
        addView(legend, Ui.matchWidth());
    }

    public void refresh() {
        int idx = act.selectedBot();
        if (idx < 0 || idx >= act.snap.bots.size()) {
            info.setText("No bot selected");
            stats.setText("");
            canvas.setMap(null, 0, 0, 0, 0, false, 0, 0, null);
            return;
        }
        Snapshot.BotInfo b = act.snap.bots.get(idx);
        String worldText = b.world == null || b.world.isEmpty() ? "-" : b.world;
        String posText = b.hasPos ? "(" + b.tileX + ", " + b.tileY + ")" : "-";
        int seedId = b.automation != null ? b.automation.rotationSeedId : 0;
        int blockId = seedId > 1 ? seedId - 1 : 0;
        boolean hasMap = b.worldW > 0 && b.worldH > 0 && b.tiles != null && b.tiles.length >= b.worldW * b.worldH;
        if (hasMap) {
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
        canvas.setMap(hasMap ? b.tiles : null, b.worldW, b.worldH, b.tileX, b.tileY, b.hasPos,
                blockId, seedId, b.drops);
    }

    private static final class MapCanvas extends View {
        private static final int C_EMPTY = 0xFF0E1420;
        private static final int C_GRID = 0xFF131A28;
        private static final int C_DIRT = 0xFF5B4636;
        private static final int C_TREE = 0xFF2F8F58;
        private static final int C_BLOCK = 0xFF8A5CC7;
        private static final int C_DOOR = 0xFFC79A3A;
        private static final int C_OTHER = 0xFF4A6FA5;
        private static final int C_DROP = 0xFFFABB59;

        private final Paint paint = new Paint();
        private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF rect = new RectF();
        private int[] tiles;
        private int w, h, tx, ty, blockId, seedId;
        private boolean hasPos;
        private List<Snapshot.DropInfo> drops;

        MapCanvas(Context c) {
            super(c);
            setBackgroundColor(Ui.INSET);
            paint.setStyle(Paint.Style.FILL);
            paint.setAntiAlias(false);
            textPaint.setColor(Ui.MUTED);
            textPaint.setTextSize(Ui.sp(12f));
        }

        void setMap(int[] tiles, int w, int h, int tx, int ty, boolean hasPos, int blockId, int seedId,
                    List<Snapshot.DropInfo> drops) {
            boolean changed = this.tiles != tiles || this.w != w || this.h != h || this.tx != tx ||
                    this.ty != ty || this.hasPos != hasPos || this.blockId != blockId ||
                    this.seedId != seedId || this.drops != drops ||
                    (drops != null && drops.size() != 0);
            this.tiles = tiles;
            this.w = w;
            this.h = h;
            this.tx = tx;
            this.ty = ty;
            this.hasPos = hasPos;
            this.blockId = blockId;
            this.seedId = seedId;
            this.drops = drops;
            if (changed) invalidate();
        }

        @Override
        protected void onDraw(Canvas c) {
            super.onDraw(c);
            float vw = getWidth();
            float vh = getHeight();
            if (vw <= 0 || vh <= 0) return;
            if (tiles == null || w <= 0 || h <= 0 || tiles.length < w * h) {
                c.drawText("Waiting for map...", Ui.dp(8), vh / 2f, textPaint);
                return;
            }
            float cell = Math.min(vw / (float) w, vh / (float) h);
            float ox = (vw - cell * w) / 2f;
            float oy = (vh - cell * h) / 2f;
            rect.set(ox, oy, ox + cell * w, oy + cell * h);
            paint.setColor(C_EMPTY);
            c.drawRect(rect, paint);
            float gap = cell > 6f ? 0.7f : 0f;
            for (int y = 0; y < h; ++y) {
                int row = y * w;
                float top = oy + y * cell;
                for (int x = 0; x < w; ++x) {
                    int id = tiles[row + x];
                    int color;
                    if (id == 0) {
                        if ((x + y) % 2 == 0) color = C_GRID;
                        else continue;
                    } else if (seedId > 0 && id == seedId) {
                        color = C_TREE;
                    } else if (blockId > 0 && id == blockId) {
                        color = C_BLOCK;
                    } else if (id == 2 || id == 6 || id == 8) {
                        color = C_DIRT;
                    } else if (id == 12 || id == 340 || id == 5036) {
                        color = C_DOOR;
                    } else {
                        color = C_OTHER;
                    }
                    paint.setColor(color);
                    float l = ox + x * cell;
                    c.drawRect(l, top, l + cell - gap, top + cell - gap, paint);
                }
            }
            if (drops != null && cell > 1.5f) {
                paint.setColor(C_DROP);
                float r = Math.max(cell * 0.32f, 1.2f);
                for (Snapshot.DropInfo d : drops) {
                    if (d.x < 0 || d.y < 0 || d.x >= w || d.y >= h) continue;
                    float cx = ox + (d.x + 0.5f) * cell;
                    float cy = oy + (d.y + 0.5f) * cell;
                    c.drawCircle(cx, cy, r, paint);
                }
            }
            if (hasPos && tx >= 0 && ty >= 0 && tx < w && ty < h) {
                float cx = ox + (tx + 0.5f) * cell;
                float cy = oy + (ty + 0.5f) * cell;
                float rr = Math.max(cell * 0.9f, Ui.dp(4));
                paint.setColor(0x80000000);
                c.drawCircle(cx, cy, rr * 1.35f, paint);
                paint.setColor(Ui.ACCENT_SOFT);
                c.drawCircle(cx, cy, rr, paint);
                paint.setColor(Ui.TEXT);
                c.drawCircle(cx, cy, rr * 0.45f, paint);
                if (cell >= 3f) {
                    paint.setColor(Ui.TEXT);
                    float lx = ox + tx * cell;
                    float ly = oy + ty * cell;
                    float th = Math.max(cell * 0.22f, 1.5f);
                    c.drawRect(lx, ly, lx + cell, ly + th, paint);
                    c.drawRect(lx, ly, lx + th, ly + cell, paint);
                    c.drawRect(lx + cell - th, ly, lx + cell, ly + cell, paint);
                    c.drawRect(lx, ly + cell - th, lx + cell, ly + cell, paint);
                }
            }
        }
    }
}
