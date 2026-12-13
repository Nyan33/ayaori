// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.util.Arrays;

// Deterministic, UI-thread only. MotionEvent pointer IDs, not pointer indices,
// own pitches. Releasing one of two fingers on a key must not stop the other.
final class Keybed {
    interface Output {
        boolean note(int id,int key,int velocity);
        void quiet(String reason);
    }
    static final int[] WHITE={0,2,4,5,7,9,11,12}, BLACK={1,3,-1,6,8,10,-1};
    static final float HALF_BLACK=.30f, BLACK_HEIGHT=.61f;
    static final String[] NAMES={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    private final int[] fingers=new int[32], owners=new int[128];
    final Output out;
    private int root=60;
    Keybed(Output out) { this.out=out; Arrays.fill(fingers,-1); }
    int base() { return root; }
    boolean active(int key) { return owners[key]>0; }
    static String name(int key) { return NAMES[key%12]+(key/12-1); }
    static int hit(float x,float y) {
        if(!(x>=0 && x<8 && y>=0 && y<1))return -1;
        int boundary=Math.round(x);
        if(y<BLACK_HEIGHT && boundary>=1 && boundary<=BLACK.length &&
           Math.abs(x-boundary)<HALF_BLACK && BLACK[boundary-1]>=0)return BLACK[boundary-1];
        return WHITE[(int)x];
    }
    void octave(int delta) {
        int next=Math.max(24,Math.min(96,root+12*Integer.signum(delta)));
        if(next!=root) { quiet("octave");root=next; }
    }
    void quiet(String reason) {
        Arrays.fill(fingers,-1);
        Arrays.fill(owners,0);
        out.quiet(reason);
    }
    void up(int id) {
        if(id<0 || id>=fingers.length)return;
        int old=fingers[id];
        fingers[id]=-1;
        if(old>=0 && --owners[old]==0 && !out.note(id,old,0))quiet("overflow");
    }
    void move(int id,float x,float y) {
        if(id<0 || id>=fingers.length) { quiet("bad pointer");return; }
        int offset=hit(x,y), next=offset<0?-1:root+offset;
        if(next==fingers[id])return;
        up(id);
        if(next<0)return;
        fingers[id]=next;
        int velocity=80+Math.round(40*y);
        if(owners[next]++==0 && !out.note(id,next,velocity))quiet("overflow");
    }
}
