// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.*;
import java.util.Arrays;

public final class RecallProbeTest {
    private static byte[] stream(String sound) throws IOException {
        ByteArrayOutputStream data=new ByteArrayOutputStream();
        try(DataOutputStream out=new DataOutputStream(data)) {
            out.writeBytes("AYARCL01");
            for(int i=0;i<28;i++) {
                out.write(i);
                out.write(0);
                out.write(i==8?'N':i==20?'-':'.');
                out.write(0);
                for(int n=0;n<4096;n++) {
                    int value=0;
                    if(i>=8 && i<20) {
                        double clock=2*Math.PI*((i-8)*4096+n)/48000.;
                        if(sound.contains("C")) value+=(int)(240*Math.sin(clock*261.625565));
                        if(sound.contains("G")) value+=(int)(240*Math.sin(clock*391.995436));
                    }
                    out.write(value);
                    out.write(value>>8);
                    out.write(value);
                    out.write(value>>8);
                }
            }
        }
        return data.toByteArray();
    }
    private static void verify(byte[] bytes,boolean dexed) throws IOException {
        ByteArrayOutputStream request=new ByteArrayOutputStream();
        DataInputStream replies=new DataInputStream(new ByteArrayInputStream(bytes));
        String status=RecallProbe.run(replies,request,dexed);
        if(replies.read()!=-1 || !request.toString("US-ASCII").equals("........N...........-.......q") ||
           !status.startsWith("STATE_PCM_OK note="+(dexed?"C4":"G4")))
            throw new AssertionError("incorrect replay exchange");
        System.out.println(status);
    }
    private static void reject(byte[] replies,boolean dexed) {
        try { verify(replies,dexed); throw new AssertionError("accepted corrupt replay"); }
        catch(IOException expected) { /* expected */ }
    }
    public static void main(String[] args) throws Exception {
        byte[] c=stream("C"),g=stream("G");
        verify(c,true);
        verify(g,false);
        reject(c,false);
        reject(g,true);
        reject(stream("CG"),true);
        reject(stream(""),false);
        reject(Arrays.copyOf(c,c.length-2),true);
        for(int offset:new int[]{0,8,10,11,12}) {
            byte[] copy=c.clone();
            copy[offset]^=1;
            reject(copy,true);
        }
        if(args.length==2) {
            verify(java.nio.file.Files.readAllBytes(java.nio.file.Paths.get(args[0])),true);
            verify(java.nio.file.Files.readAllBytes(java.nio.file.Paths.get(args[1])),false);
        }
        System.out.println("RECALL_PROBE_OK stale polyphony, wrong pitch, silence and corrupt replies rejected");
    }
}
