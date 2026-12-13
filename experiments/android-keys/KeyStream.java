// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.util.concurrent.TimeUnit;
import java.io.*;
import java.util.function.BooleanSupplier;

// Producer (never the UI or the audio callback). The system reads AudioTrack
// independently. There is just one bounded request outstanding to the plug-in.
final class KeyStream {
    interface Sink {
        void write(float[] samples) throws Exception;
        long played();
        int underruns();
        String route();
        void ready();
        void level(float peak);
        void log(String line);
    }
    static void pump(KeyPipe wire,KeyQueue input,WorkerGuard guard,Sink sink,BooleanSupplier stop)
            throws Exception {
        Meter meter=new Meter();
        boolean ready=false;
        long lastHead=0,lastMotion=System.nanoTime();
        float peak=0;
        int events=0;
        while(!stop.getAsBoolean()) {
            input.next(wire);meter.acceptEvents(wire);
            guard.arm("AYK1 packet",3000);
            long submitted=System.nanoTime();
            wire.exchange();
            long received=System.nanoTime();
            if(stop.getAsBoolean())break;
            if(received-submitted>TimeUnit.SECONDS.toNanos(1))throw new IOException("late AYK1 packet");
            sink.write(wire.audio);
            long head=sink.played();
            if(head!=lastHead) { lastMotion=System.nanoTime();lastHead=head; }
            else if(System.nanoTime()-lastMotion>TimeUnit.SECONDS.toNanos(3))
                throw new IOException("Android audio output stopped");
            int seq=wire.seq-1;
            if(!ready && head>=4*KeyPipe.FRAMES) {
                ready=true;
                sink.log("KEYS_READY seq="+seq+" played="+head+" route="+sink.route());
                sink.ready();
            }
            for(int i=0;i<wire.count;i++) {
                events++;
                sink.log("KEYS_ACK seq="+seq+" pointer="+wire.id[i]+" key="+wire.key(i)+
                         " velocity="+wire.velocity(i)+" played="+head+
                         " eventUs="+(wire.eventTime[i]/1000)+" replyUs="+(received/1000));
            }
            if(wire.operation==KeyPipe.QUIET)sink.log("KEYS_QUIET seq="+seq+" played="+head);
            if(meter.push(wire))
                sink.log("KEYS_PCM "+meter.report()+" played="+head+" underruns="+sink.underruns());
            peak=Math.max(peak,wire.peak);
            if((seq&15)==15) { sink.level(peak);peak=0; }
            if((seq&1023)==1023)
                sink.log("KEYS_TRACK seq="+seq+" played="+head+" route="+sink.route()+
                         " underruns="+sink.underruns());
        }
        guard.arm("AYK1 close",15000);
        wire.start(KeyPipe.CLOSE);
        wire.exchange(); // Close also releases every note held by the worker.
        sink.log("KEYS_END packets="+wire.seq+" events="+events+" played="+sink.played()+
                 " underruns="+sink.underruns()+" route="+sink.route());
    }
}
