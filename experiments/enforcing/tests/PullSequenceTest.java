// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;
import java.io.*;

public final class PullSequenceTest {
    private static void check(boolean ok) {
        if(!ok) throw new AssertionError();
    }
    private static DataInputStream bytes(int... values) {
        ByteArrayOutputStream data=new ByteArrayOutputStream();
        for(int i:values) data.write(i);
        return new DataInputStream(new ByteArrayInputStream(data.toByteArray()));
    }
    private static void reject(PullSequence s,int... packet) throws Exception {
        int prior=s.count();
        try { s.acknowledge(bytes(packet)); throw new AssertionError("accepted invalid packet"); }
        catch(IOException expected) { check(prior==s.count()); }
    }
    private static void run(int at) throws Exception {
        boolean live=at>=0;
        PullSequence sequence=new PullSequence(live);
        int next=Math.max(28,at+8), notes=0, events=0;
        check(sequence.header().equals(live?"AYAEDIT1":"AYALIVE1"));
        while(!sequence.done()) {
            int i=sequence.count(), cmd=sequence.command();
            if(i==8 || i==next) {
                check(cmd==(live?'N':i==8?'C':'G'));
                notes++;
            } else if(i==20 || i==next+12) check(cmd=='-');
            else check(cmd=='.');
            if(i==0) {
                reject(sequence);
                reject(sequence,1,0,cmd,0);
                if(live) {
                    reject(sequence,0,0,cmd);
                    reject(sequence,0,0,cmd,1);
                    reject(sequence,0,0,cmd,2);
                }
            }
            if(live && i==at+1) reject(sequence,i,i>>8,cmd,0);
            if(cmd!='.') events++;
            boolean applied=sequence.acknowledge(live?bytes(i,i>>8,cmd,i>=at?1:0):bytes(i,cmd));
            check(applied==(i==at));
        }
        check(events==4 && notes==2 && sequence.count()==next+20);
        try { sequence.command(); throw new AssertionError("extra request"); }
        catch(IOException expected) { /* terminal state */ }
    }
    public static void main(String[] args) throws Exception {
        for(int trigger:new int[]{-1,14,20,21,255,256,1024,4067}) run(trigger);
        PullSequence stalled=new PullSequence(true);
        for(int i=0;i<4095;++i) {
            int cmd=stalled.command();
            if(i==4068) reject(stalled,i,i>>8,cmd,1);
            stalled.acknowledge(bytes(i,i>>8,cmd,0));
        }
        check(!stalled.done());
        try { stalled.command(); throw new AssertionError("unbounded wait"); }
        catch(IOException expected) { /* bounded failure */ }
        System.out.println("PULL_SEQUENCE_OK standalone, 7 timings, rollover, bounds and corrupt replies");
    }
}
