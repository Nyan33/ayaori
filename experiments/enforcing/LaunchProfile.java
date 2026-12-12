// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;

// The installer signs exactly one fixture + test mode. Starting through the
// launcher, or resuming from another app, cannot select another payload.
enum LaunchProfile {
    SYNTH_PAIR, SYNTH_WINDOW, SYNTH_LIVE, DEXED_DSP, DEXED_RECOVERY, DEXED_WINDOW, DEXED_LIVE;

    static LaunchProfile read(InputStream source) throws IOException {
        byte[] raw=new byte[32];
        int n=0,value;
        while((value=source.read())!=-1) {
            if(n>=raw.length) throw new IOException("oversize launch profile");
            raw[n++]=(byte)value;
        }
        try { return valueOf(new String(raw,0,n,StandardCharsets.US_ASCII)); }
        catch(IllegalArgumentException reason) { throw new IOException("unknown launch profile",reason); }
    }

    boolean guiOnly() { return this==SYNTH_WINDOW || this==DEXED_WINDOW; }
    boolean integrated() { return this==SYNTH_LIVE || this==DEXED_LIVE; }
    boolean dexedWindow() { return this==DEXED_WINDOW || this==DEXED_LIVE; }
    boolean dexedDSP() { return this==DEXED_DSP || this==DEXED_RECOVERY; }
    String workerMode() {
        if(dexedDSP()) return "dexed";
        if(dexedWindow()) return integrated()?"dexed-live":"dexed-window";
        return integrated()?"integrated":"editor";
    }
    String instrument() { return dexedDSP() || dexedWindow()?"Dexed":"Note Expression Synth"; }
}
