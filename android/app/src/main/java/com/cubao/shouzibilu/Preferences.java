// SPDX-License-Identifier: GPL-3.0-only
package com.cubao.shouzibilu;

import android.content.Context;
import android.content.SharedPreferences;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class Preferences {
    private final SharedPreferences prefs;
    final Map<String, String> schemes = new LinkedHashMap<>();
    final Map<String, String> hints = new LinkedHashMap<>();
    final String scheme;
    final String punctuation;
    final int lens;
    final int distance;
    final boolean haptic;

    static SharedPreferences storage(Context context) {
        return context.getSharedPreferences("keyboard", Context.MODE_PRIVATE);
    }

    Preferences(Context context) {
        prefs = storage(context);
        String selected = prefs.getString("scheme", "ziranma");
        schemes.put("full", "全拼");
        try {
            JSONArray profiles = new JSONArray(NativeIme.schemes());
            for (int i = 0; i < profiles.length(); i++) {
                JSONObject profile = profiles.getJSONObject(i);
                String name = profile.getString("name");
                schemes.put(name, "双拼 · " + profile.getString("label"));
                if (!name.equals(selected)) continue;
                JSONObject initials = profile.getJSONObject("initials");
                JSONObject finals = profile.getJSONObject("finals");
                for (char c : "abcdefghijklmnopqrstuvwxyz;".toCharArray()) {
                    String key = String.valueOf(c);
                    List<String> sounds = new ArrayList<>();
                    if (initials.has(key)) sounds.add(initials.getString(key));
                    JSONArray values = finals.optJSONArray(key);
                    if (values != null) {
                        for (int j = 0; j < values.length(); ++j) sounds.add(values.getString(j));
                    }
                    hints.put(key, String.join(" · ", sounds));
                }
            }
        } catch (JSONException | LinkageError e) {
            // The system picker and English keys remain accessible if JNI cannot load.
        }
        scheme = schemes.containsKey(selected) ? selected : "full";
        punctuation = prefs.getString("punct", "zh");
        lens = prefs.getInt("lens", 0);
        distance = prefs.getInt("distance", 13);
        haptic = prefs.getBoolean("haptic", false);
    }

    void save(String key, Object value) {
        SharedPreferences.Editor edit = prefs.edit();
        if (value instanceof Integer) edit.putInt(key, (Integer) value);
        else if (value instanceof Boolean) edit.putBoolean(key, (Boolean) value);
        else edit.putString(key, (String) value);
        edit.apply();
    }
}
