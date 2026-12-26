// SPDX-License-Identifier: GPL-3.0-only
package com.cubao.shouzibilu;

final class Flick {
    // Corner indices are in reading order. The origin is the exact touchdown,
    // independent of the key's center. Distances here are dp.
    static int pick(int previous, float x, float y, int threshold) {
        double distance = Math.hypot(x, y);
        if (distance <= Math.min(7, threshold * .55)) return -1;
        if (previous < 0) {
            if (distance < threshold || Math.min(Math.abs(x), Math.abs(y)) < distance * .23) return -1;
            return (x > 0 ? 1 : 0) + (y > 0 ? 2 : 0);
        }
        double margin = Math.max(4, distance * .14);
        int column = Math.abs(x) > margin ? (x > 0 ? 1 : 0) : previous & 1;
        int row = Math.abs(y) > margin ? (y > 0 ? 2 : 0) : previous & 2;
        return column + row;
    }

    static final String[] GROUPS = {
        "12qw", "34er", "56ty", "78ui", "90op", "-=[]",
        "aszx", "dfcv", "ghbn", "jkm,", "l;./"
    };
    static final String[] SYMBOLS = {
        "`-~_", "=+[]", "{}()", "<>|\\", "!?@#", "「」『』",
        "$%&*", "^:\"'", "《》、…", "“”‘’", "，。；？"
    };

    static char character(int group, int corner, boolean caps, boolean shift, boolean symbols) {
        if (symbols) return SYMBOLS[group].charAt(corner);
        char c = GROUPS[group].charAt(corner);
        if (c >= 'a' && c <= 'z') return caps != shift ? Character.toUpperCase(c) : c;
        return shift ? "!@#$%^&*()_+{}:<>?".charAt("1234567890-=[];,./".indexOf(c)) : c;
    }

    private Flick() {}
}
