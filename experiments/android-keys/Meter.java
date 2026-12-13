// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

// Analyze the exact returned, interleaved PCM. No file playback, audio
// recording, pitch generator or microphone. Run outside device callbacks.
final class Meter {
    private final boolean[] held=new boolean[128];
    private final float[] samples=new float[4096];
    private int count, skip, sounding;
    private boolean pending=true;
    int firstSeq;
    float peak;
    void acceptEvents(KeyPipe pipe) {
        if(pipe.operation==KeyPipe.QUIET) {
            java.util.Arrays.fill(held,false);
            sounding=0;
        } else if(pipe.count==0)return;
        for(int i=0;i<pipe.count;i++) {
            int key=pipe.key(i);
            boolean down=pipe.velocity(i)>0;
            if(held[key]!=down)sounding+=down?1:-1;
            held[key]=down;
        }
        pending=true;count=0;peak=0;
        skip=sounding==0?36:4;
    }
    boolean push(KeyPipe wire) {
        if(!pending)return false;
        if(skip>0) { skip--;return false; }
        if(count==0)firstSeq=wire.seq-1;
        peak=Math.max(peak,wire.peak);
        for(int i=0;i<wire.audio.length;i+=2)samples[count++]=wire.audio[i];
        if(count<samples.length)return false;
        pending=false;
        return true;
    }
    double amplitude(int key) {
        double phase=2*Math.PI*440*Math.pow(2,(key-69)/12.0)/KeyPipe.RATE;
        double coeff=2*Math.cos(phase), z1=0,z2=0;
        for(float s:samples) {
            double z=s+coeff*z1-z2;
            z2=z1;z1=z;
        }
        return 2*Math.sqrt(Math.max(0,z1*z1+z2*z2-coeff*z1*z2))/samples.length;
    }
    String report() {
        StringBuilder text=new StringBuilder("first=").append(firstSeq)
            .append(" frames=").append(samples.length).append(" voices=").append(sounding)
            .append(" peak=").append(peak);
        for(int key=0;key<128;key++) {
            if(held[key] || key==60 || key==64 || key==67)
                text.append(' ').append(Keybed.name(key)).append('=').append((float)amplitude(key));
        }
        return text.toString();
    }
}
