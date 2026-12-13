// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.*;
import java.util.*;
import java.util.concurrent.TimeUnit;
import static dev.ayaoriqa.KeyTest.check;

// The real producer, queue, worker guard, plug-in and protocol, with just the
// device sink replaced. These speaker-independent tests never run in the APK.
public final class StreamTest implements KeyStream.Sink,Keybed.Output {
    final KeyQueue queue=new KeyQueue();
    final Keybed keyboard=new Keybed(this);
    int blocks,edges,acks,resets,windows;
    boolean armed,stop;
    float largest;
    public boolean note(int id,int key,int velocity) {
        check(armed,"input before audio progress");
        edges++;
        return queue.push(id,key,velocity,System.nanoTime());
    }
    public void quiet(String why) {queue.reset();}
    public void ready() {check(!armed && blocks==4,"premature arm");armed=true;}
    public void level(float v) {largest=Math.max(largest,v);}
    public void write(float[] frames) {
        check(frames.length==512,"device frame mismatch");
        blocks++;
        switch(blocks) {
            case 20:keyboard.move(9,.5f,.80f);break;
            case 74:keyboard.up(9);break;
            case 154:keyboard.move(5,4.5f,.80f);break;
            case 204:keyboard.up(5);break;
            case 280:keyboard.move(8,.5f,.8f);keyboard.move(5,4.5f,.8f);break;
            case 340:keyboard.quiet("interrupted");break;
            case 430:keyboard.move(3,2.5f,.8f);break;
            case 480:stop=true;break;
        }
    }
    public String route() {return "TEST_SINK";}
    public int underruns() {return 0;}
    public long played() {return blocks*256L;}
    public void log(String msg) {
        if(msg.startsWith("KEYS_ACK"))acks++;
        if(msg.startsWith("KEYS_QUIET"))resets++;
        if(msg.startsWith("KEYS_PCM")) {
            windows++;
            Map<String,Float> values=new HashMap<>();
            for(String item:msg.split(" "))if(item.contains("=")){
                String[] pair=item.split("=");values.put(pair[0],Float.valueOf(pair[1]));
            }
            if(values.get("voices")==0)check(values.get("peak")<1e-6,"tail not silent");
            if(blocks==40)check(values.get("C4")>.05 && values.get("G4")<.01,"bad C4");
            if(blocks==174)check(values.get("G4")>.05 && values.get("C4")<.01,"bad G4");
            if(blocks==300)check(values.get("G4")>.05 && values.get("C4")>.05,"bad chord");
            if(blocks==450)check(values.get("E4")>.05,"bad E4");
        }
        System.out.println(msg);
    }
    void play(String[] command) throws Exception {
        Process p=new ProcessBuilder(command).redirectError(ProcessBuilder.Redirect.INHERIT).start();
        try(WorkerGuard guard=new WorkerGuard(p,20000)) {
            KeyPipe wire=new KeyPipe(guard.open("AYK1"),p.getOutputStream());
            KeyStream.pump(wire,queue,guard,this,()->stop);
            check(p.waitFor(12,TimeUnit.SECONDS) && p.exitValue()==0,"worker failed");
            guard.check();
            check(edges==7 && acks==edges && windows==8 && resets==1 &&
                  blocks==480 && largest>.15f && largest<1,"stream counts");
        }
    }
    public static void main(String[] args) throws Exception {
        for(int i=0;i<2;i++)new StreamTest().play(args);
        System.out.println("KEYS_STREAM_OK two sessions, seven edges each, eight windows each, clean held close and restart");
    }
}
