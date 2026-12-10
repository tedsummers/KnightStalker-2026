package com.knightstalker2026.uci;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.TextView;

public class MainActivity extends Activity {
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        TextView tv = new TextView(this);
        tv.setText(
            "KnightStalker 2026\n" +
            "Pure 64-Square Bitboard ISO C23 Chess Engine\n\n" +
            "Open Exchange (OEX) chess engine installed.\n" +
            "Features: Pure 64-square Magic Bitboards, Lockless 4-way Zobrist TT, " +
            "Lazy SMP multi-threading, PVS + LMR + Singular Extensions + ProbCut + Bitboard SEE, " +
            "tapered bitboard eval + built-in KPK bitbase, and Syzygy 3-7 piece tablebases (SyzygyPath).\n\n" +
            "Bundled native ABIs: arm64-v8a, armeabi-v7a, x86_64, x86.\n\n" +
            "Open any OEX-compatible Android chess GUI (DroidFish, Chess for Android, " +
            "Acid Ape Chess, Chessis, Analyze This, etc.) and select " +
            "\"KnightStalker 2026\" from the engine list."
        );
        tv.setTextSize(16f);
        tv.setPadding(48, 96, 48, 48);
        tv.setGravity(Gravity.START);
        setContentView(tv);
    }
}
