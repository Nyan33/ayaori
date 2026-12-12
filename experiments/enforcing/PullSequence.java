// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.DataInputStream;
import java.io.IOException;

// One outstanding pull; no score or PCM stored here. The Android driver
// never sends a parameter. Only the VST3 editor may change the reply bit.
final class PullSequence {
    final boolean integrated;
    private int index, second;
    private boolean changed;

    PullSequence(boolean integrated) {
        this.integrated=integrated;
        second=integrated?-1:28;
    }

    int count() { return index; }
    boolean done() { return second>=0 && index==second+20; }
    String header() { return integrated?"AYAEDIT1":"AYALIVE1"; }

    int command() throws IOException {
        if(done() || index>=4095) throw new IOException("missing gesture or extra request");
        if(index==8 || index==second) return integrated?'N':index==8?'C':'G';
        return index==20 || (second>=0 && index==second+12)?'-':'.';
    }

    // True exactly once: the first successful post-gesture block.
    boolean acknowledge(DataInputStream in) throws IOException {
        int response=in.readUnsignedByte();
        if(integrated) response|=in.readUnsignedByte()<<8;
        if(response!=index || in.readUnsignedByte()!=command())
            throw new IOException("worker framing at "+index);
        boolean transition=false;
        if(integrated) {
            int value=in.readUnsignedByte();
            if(value>1 || (changed && value!=1)) throw new IOException("invalid bypass at "+index);
            if(value==1 && !changed) {
                if(index<14 || index+28>4095) throw new IOException("gesture out of range at "+index);
                transition=changed=true;
                second=Math.max(28,index+8);
            }
        }
        ++index;
        return transition;
    }
}
