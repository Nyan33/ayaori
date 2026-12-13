// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.*;
import java.nio.*;
import java.util.Arrays;
import java.util.concurrent.TimeUnit;
import static dev.ayaoriqa.KeyTest.check;

public final class BridgeTest {
    private static void refuse(byte[] data,String why) throws Exception {
        try {
            KeyPipe wire=new KeyPipe(new DataInputStream(new ByteArrayInputStream(data)),new ByteArrayOutputStream());
            wire.start(KeyPipe.PULL);wire.exchange();
            throw new AssertionError("accepted "+why);
        } catch(IOException ok) { /* Fail closed. */ }
    }
    private static void invalid() throws Exception {
        ByteBuffer source=ByteBuffer.allocate(12+2056).order(ByteOrder.LITTLE_ENDIAN);
        source.putInt(48000).putShort((short)256).putShort((short)2).putInt(0).putInt(KeyPipe.MAGIC).putInt(0);
        byte[] good=source.array();
        for(int n:new int[]{0,11,12,21,1025,2067})refuse(Arrays.copyOf(good,n),"partial");
        for(int n:new int[]{0,4,6,8,12,16}){byte[] bad=good.clone();bad[n]^=1;refuse(bad,"bad field");}
        for(float value:new float[]{Float.NaN,Float.NEGATIVE_INFINITY,-1.1f,1.01f}){
            byte[] bad=good.clone();
            ByteBuffer.wrap(bad).order(ByteOrder.LITTLE_ENDIAN).putFloat(bad.length-4,value);
            refuse(bad,"bad sample");
        }
        System.out.println("BRIDGE_GUARDS_OK wrong rate, block, channel, reserved, magic, sequence, six partial packets, four bad floats");
    }
    private static void run(String[] command) throws Exception {
        Process p=new ProcessBuilder(command).redirectError(ProcessBuilder.Redirect.INHERIT).start();
        try(WorkerGuard guard=new WorkerGuard(p,30000)) {
            KeyPipe wire=new KeyPipe(guard.open("AYK1"),p.getOutputStream());
            KeyQueue input=new KeyQueue();
            Keybed keys=new Keybed(new Keybed.Output() {
                public boolean note(int id,int key,int velocity) {return input.push(id,key,velocity,1);}
                public void quiet(String reason) {input.reset();}
            });
            Meter meter=new Meter();
            int checks=0;
            for(int block=0;block<480;block++) {
                switch(block) {
                    case 20: keys.move(5,.5f,.75f);break;       // C4
                    case 64: keys.up(5);break;
                    case 130: keys.move(1,4.5f,.75f);break;  // G4
                    case 165: keys.move(1,.5f,.75f);break;  // glide to C4
                    case 200: keys.up(1);break;
                    case 263: keys.move(3,4.5f,.75f);keys.move(5,.5f,.75f);break;
                    case 297: keys.up(5);break;
                    case 340: keys.quiet("focus");break;
                    case 410: keys.move(5,1,.50f);break;   // C#4
                    case 438: keys.move(5,2.5f,.75f);break;// E4
                }
                input.next(wire);
                meter.acceptEvents(wire);
                guard.arm("AYK1",5000);wire.exchange();
                if(!meter.push(wire))continue;
                System.out.println("PCM "+meter.report());
                if(block<20 || (block>=64 && block<130) || (block>=200 && block<263) ||
                   (block>=340 && block<410))check(meter.peak<1e-6,"held after release");
                else {
                    for(int k:new int[]{60,61,64,67}) {
                        double level=meter.amplitude(k);
                        if(keys.active(k))check(level>.04,"wrong note "+k);
                        if(!keys.active(k) && (k==60 || k==67))check(level<.025,"sticky note "+k);
                    }
                }
                checks++;
            }
            check(checks==11,"missing attack/release window "+checks);
            wire.start(KeyPipe.CLOSE);wire.exchange();
            check(p.waitFor(10,TimeUnit.SECONDS) && p.exitValue()==0,"clean held shutdown");
            guard.check();
            System.out.println("KEYS_BRIDGE_OK one worker, 480 packets, 11 measurements, chord/glide/C#4, release, focus loss, held shutdown");
        }
    }
    public static void main(String[] command) throws Exception {
        invalid();run(command);
    }
}
