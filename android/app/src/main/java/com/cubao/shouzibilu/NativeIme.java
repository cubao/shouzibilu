// SPDX-License-Identifier: GPL-3.0-only
package com.cubao.shouzibilu;

import android.content.res.AssetManager;
import java.util.Arrays;

final class NativeIme implements AutoCloseable {
    static { System.loadLibrary("shouzibilu"); }

    static final class Result {
        final String commit, preedit;
        final int page, pages;
        final String[] candidates;

        Result(String[] row) {
            commit = row[0];
            preedit = row[1];
            page = Integer.parseInt(row[2]);
            pages = Integer.parseInt(row[3]);
            candidates = Arrays.copyOfRange(row, 4, row.length);
        }
    }

    final String scheme;
    final boolean hasModel;
    private long handle;

    NativeIme(AssetManager assets, String scheme) {
        this.scheme = scheme;
        handle = create(assets, scheme);
        if (handle == 0) throw new IllegalStateException("Dictionary unavailable");
        hasModel = hasModel(handle);
    }

    void reset(String style) { reset(handle, style); }

    Result press(String key) {
        return new Result(step(handle, key));
    }

    @Override public void close() {
        destroy(handle);
        handle = 0;
    }

    static native String schemes();
    private static native long create(AssetManager assets, String scheme);
    private static native boolean hasModel(long handle);
    private static native void reset(long handle, String style);
    private static native String[] step(long handle, String key);
    private static native void destroy(long handle);
}
