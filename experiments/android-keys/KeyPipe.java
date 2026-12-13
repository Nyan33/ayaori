// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.*;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;

// Wire peer for ../vst3-host/live_wire.hpp. One request in flight, no
// desynchronization recovery after Hello, and no command accepts file paths.
final class KeyPipe {
    static final int RATE=48000, FRAMES=256, MAX=32, MAGIC=0x314b5941;
    static final int PULL=1, QUIET=2, CLOSE=3;
    final byte[] request=new byte[76], packet=new byte[2056];
    final float[] audio=new float[FRAMES*2];
    final long[] eventTime=new long[MAX];
    final int[] id=new int[MAX];
    private final ByteBuffer req=ByteBuffer.wrap(request).order(ByteOrder.LITTLE_ENDIAN);
    private final ByteBuffer pcm=ByteBuffer.wrap(packet).order(ByteOrder.LITTLE_ENDIAN);
    private final DataInputStream in;
    private final OutputStream out;
    int seq, count, operation;
    float peak;

    KeyPipe(DataInputStream input,OutputStream output) throws IOException {
        in=input;out=output;
        // WorkerGuard.open already consumed AYK1 while skipping any Wine banner.
        in.readFully(packet,4,12);
        if(pcm.getInt(4)!=RATE || pcm.getShort(8)!=FRAMES ||
           pcm.getShort(10)!=2 || pcm.getInt(12)!=0)throw new IOException("unexpected AYK1 format");
    }
    void start(int op) {
        Arrays.fill(request,(byte)0);
        count=0;operation=op;
        req.putInt(0,MAGIC).putInt(4,seq).put(8,(byte)op);
    }
    int key(int i) { return request[12+2*i]&255; }
    int velocity(int i) { return request[13+2*i]&255; }
    void add(int pointer,int key,int velocity,long time) {
        if(count==MAX || operation!=PULL || key<0 || key>127 || velocity<0 || velocity>127)
            throw new IllegalArgumentException("invalid AYK1 event");
        id[count]=pointer;eventTime[count]=time;
        request[12+2*count]=(byte)key;request[13+2*count]=(byte)velocity;
        request[9]=(byte)++count;
    }
    void exchange() throws IOException {
        out.write(request);out.flush();
        if(operation==CLOSE)return;
        in.readFully(packet);
        if(pcm.getInt(0)!=MAGIC || pcm.getInt(4)!=seq)throw new IOException("stale AYK1 reply");
        pcm.position(8);
        peak=0;
        for(int i=0;i<audio.length;i++) {
            float sample=pcm.getFloat();
            if(!(sample>=-1 && sample<=1)) throw new IOException("invalid AYK1 audio");
            audio[i]=sample;
            peak=Math.max(peak,Math.abs(sample));
        }
        seq++;
    }
}

// This short critical section is only between the UI and a dedicated Java
// producer. Never hold it across IPC or AudioTrack, never call it in a callback.
final class KeyQueue {
    static final int LIMIT=128;
    private final int[] keys=new int[LIMIT],velocities=new int[LIMIT],ids=new int[LIMIT];
    private final long[] times=new long[LIMIT];
    private int first,size;
    private boolean panic;
    synchronized boolean push(int pointer,int key,int velocity,long time) {
        if(size==LIMIT) { reset();return false; }
        int slot=(first+size++)%LIMIT;
        keys[slot]=key;velocities[slot]=velocity;ids[slot]=pointer;times[slot]=time;
        return true;
    }
    synchronized void reset() { first=size=0;panic=true; }
    synchronized void next(KeyPipe wire) {
        if(panic) { wire.start(KeyPipe.QUIET);panic=false;return; }
        wire.start(KeyPipe.PULL);
        int n=Math.min(size,KeyPipe.MAX);
        // A very short tap can start and end within a single pull. Give its
        // attack one block instead of swallowing it in a zero-duration note.
        long lo=0,hi=0;
        for(int i=0;i<n;i++) {
            int key=keys[first];
            long bit=1L<<(key&63);
            if(velocities[first]==0 && ((key<64?lo:hi)&bit)!=0)break;
            if(key<64)lo|=bit;else hi|=bit;
            wire.add(ids[first],key,velocities[first],times[first]);
            first=(first+1)%LIMIT;size--;
        }
    }
}
