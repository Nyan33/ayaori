// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.DataInputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

// Optional second, independent in-memory check after stopping AudioTrack.
// Never feeds a parameter, generates a note locally or plays this stream.
final class RecallProbe {
    private static final int WINDOW=2048;
    private static final double C4=261.625565, G4=391.995436;

    private static void require(boolean valid,String message) throws IOException {
        if(!valid) throw new IOException("state replay: "+message);
    }

    private static int sample(byte[] pcm,int pos) {
        return (pcm[pos]&255) | pcm[pos+1]<<8;
    }

    private static double power(byte[] pcm,int offset,double hz) {
        double coeff=2*Math.cos(2*Math.PI*hz/48000.),a=0,b=0;
        for(int i=0;i<WINDOW;i++) {
            double next=sample(pcm,offset+i*4)+coeff*a-b;
            b=a;
            a=next;
        }
        return a*a+b*b-coeff*a*b;
    }

    // Same 2048-frame F32-to-PCM16 monitor criteria as measure.py.
    // Polyphony, a missing note, or the pre-edit pitch must never pass.
    private static char identify(byte[] pcm,int offset) throws IOException {
        long left=0,right=0;
        for(int i=0;i<WINDOW;i++) {
            int l=sample(pcm,offset+i*4),r=sample(pcm,offset+i*4+2);
            require(Math.abs(l)<32767 && Math.abs(r)<32767,"clipping");
            left+=(long)l*l;
            right+=(long)r*r;
        }
        long energy=Math.max(left,right);
        if(energy<WINDOW*45L*45) return '?';
        if(right>left) offset+=2;
        double c=power(pcm,offset,C4),g=power(pcm,offset,G4);
        double high=Math.max(c,g),low=Math.min(c,g);
        if(low>=.5*high && 2*low/(energy*WINDOW)>=.25) return 'P';
        if(2*high/(energy*WINDOW)<.18 || high<5*Math.max(low,1)) return '?';
        double hz=c>=g?C4:G4,peak=high;
        int best=0;
        for(int k=-7;k<=7;k++) {
            if(k==0) continue;
            double candidate=power(pcm,offset,hz+4*k);
            if(candidate>peak) { best=k; peak=candidate; }
        }
        return Math.abs(best)>2?'?':c>=g?'C':'G';
    }

    static String run(DataInputStream in,OutputStream commands,boolean dexed) throws IOException {
        byte[] header=new byte[8];
        in.readFully(header);
        require("AYARCL01".equals(new String(header,StandardCharsets.US_ASCII)),"bad handshake");
        byte[] pcm=new byte[2*WINDOW*4];
        char wanted=dexed?'C':'G';
        int matches=0;
        for(int seq=0;seq<28;seq++) {
            int command=seq==8?'N':seq==20?'-':'.';
            commands.write(command);
            commands.flush();
            int received=in.readUnsignedByte() | (in.readUnsignedByte()<<8);
            require(received==seq && in.readUnsignedByte()==command && in.readUnsignedByte()==0,
                    "invalid packet or additional parameter");
            in.readFully(pcm);
            if(seq>=8 && seq<20) {
                for(int pos=0;pos<pcm.length;pos+=WINDOW*4) {
                    char note=identify(pcm,pos);
                    require(note=='?' || note==wanted,"wrong pitch or stale polyphony");
                    if(note==wanted) matches++;
                }
            } else if(seq!=20) {
                for(byte value:pcm) require(value==0,"unexpected non-note samples");
            }
        }
        commands.write('q');
        commands.flush();
        require(matches>=(dexed?6:20),"insufficient recognized output");
        return "STATE_PCM_OK note="+wanted+"4 windows="+matches+" parameterWrites=0";
    }
}
