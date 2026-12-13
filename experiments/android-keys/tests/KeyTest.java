// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.*;
import java.nio.*;
import java.util.*;

public final class KeyTest {
    static void check(boolean ok,String message) { if(!ok)throw new AssertionError(message); }
    static final class Input implements Keybed.Output {
        final ArrayList<String> messages=new ArrayList<>();
        public boolean note(int id,int key,int velocity) {
            messages.add(id+":"+key+":"+velocity);return true;
        }
        public void quiet(String reason) { messages.add("!"+reason); }
    }
    static KeyPipe dummy() throws Exception {
        return new KeyPipe(new DataInputStream(new ByteArrayInputStream(
            ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN)
                      .putInt(48000).putShort((short)256).putShort((short)2).putInt(0).array())),
            new ByteArrayOutputStream());
    }
    public static void main(String[] args) throws Exception {
        Input input=new Input();
        Keybed keys=new Keybed(input);
        for(int i=0;i<8;i++) {
            check(Keybed.hit(i+.5f,.85f)==Keybed.WHITE[i],"white key");
            check(Keybed.hit(i+.5f,.1f)==Keybed.WHITE[i],"white top");
            if(i<7 && Keybed.BLACK[i]>=0) {
                check(Keybed.hit(i+1,.1f)==Keybed.BLACK[i],"black key");
                check(Keybed.hit(i+1,.9f)==Keybed.WHITE[i+1],"white below black");
            }
        }
        check(Keybed.hit(3,.1f)==5 && Keybed.hit(7,.1f)==12,"gap");
        check(Keybed.hit(-.1f,0)==-1 && Keybed.hit(8,0)==-1 &&
              Keybed.hit(1,1)==-1 && Keybed.hit(Float.NaN,.2f)==-1,"outside");
        keys.move(7,.5f,.75f); keys.move(7,.55f,.8f);
        keys.move(31,.4f,.6f);keys.up(7);
        check(keys.active(60) && input.messages.size()==1,"shared pitch");
        keys.move(31,4.5f,.75f); keys.move(3,1,.5f); keys.up(31);keys.move(3,-1,.5f);
        check(input.messages.toString().equals("[7:60:110, 31:60:0, 31:67:110, 3:61:100, 31:67:0, 3:61:0]"),"touch ownership/gliss");
        keys.move(2,4,.1f);keys.quiet("cancel");keys.up(2);
        check(!keys.active(66) && input.messages.get(input.messages.size()-1).equals("!cancel"),"cancel");
        keys.octave(1);check(keys.base()==72 && Keybed.name(72).equals("C5"),"octave");
        for(int j=0;j<32;j++)keys.octave(-1);check(keys.base()==24,"lower bound");
        for(int j=0;j<32;j++)keys.octave(1);check(keys.base()==96,"upper bound");
        System.out.println("KEYBED_OK all 13 notes, bounds, pointers, shared ownership, glissando, release, cancel and octave");
        KeyPipe w=dummy();KeyQueue q=new KeyQueue();
        q.push(1,60,120,2000);q.push(2,67,100,2001);q.push(1,60,0,2002);q.next(w);
        check(w.count==2 && w.key(0)==60 && w.key(1)==67 && w.velocity(1)==100 &&
              w.id[0]==1 && w.eventTime[1]==2001,"retain fast tap");
        q.next(w);check(w.count==1 && w.key(0)==60 && w.velocity(0)==0,"deferred tap release");
        for(int i=0;i<KeyQueue.LIMIT;i++)check(q.push(1,i%128,100,i),"queued");
        check(!q.push(2,67,0,0),"overflow");q.push(1,70,99,8);
        q.next(w);check(w.operation==2 && w.count==0,"overflow panic");
        q.next(w);check(w.operation==1 && w.count==1 && w.key(0)==70,"recovery");
        for(int i=0;i<75;i++)q.push(1,i,80,i);
        int n=0;for(int j=0;j<3;j++){q.next(w);check(w.count<=32,"bound");
            for(int i=0;i<w.count;i++)check(w.key(i)==n++,"queue order");}
        check(n==75,"lost event");
        System.out.println("KEY_QUEUE_OK fast tap, 128-event overflow/reset/rearm, 32-event batch and ordering");
    }
}
