// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.IOException;

// Lab output trim for the quiet default Dexed patch, not a change to the
// phone volume or to the plug-in. Hash the raw worker response first.
// Reject a clipping block before sending any of it to AudioTrack.
final class MonitorTrim {
    final int gain;
    MonitorTrim() { this(false); }
    // C4+G4 peaks at 8608; multiplying by four would clip the chord.
    MonitorTrim(boolean chord) { gain=chord?3:4; }
    private int peak;
    int peak() { return peak; }

    void apply(byte[] pcm) throws IOException {
        if(pcm.length==0 || pcm.length%4!=0) throw new IOException("invalid stereo PCM16 size");
        for(int p=0;p<pcm.length;p+=2) {
            int value=(short)((pcm[p]&255)|(pcm[p+1]<<8));
            int scaled=value*gain;
            if(Math.abs(scaled)>=32767) throw new IOException("monitor trim would clip");
            peak=Math.max(peak,Math.abs(scaled));
            pcm[p]=(byte)scaled;
            pcm[p+1]=(byte)(scaled>>8);
        }
    }
}
