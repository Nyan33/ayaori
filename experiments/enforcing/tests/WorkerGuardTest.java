// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.*;
import java.nio.file.Files;
import java.util.concurrent.TimeUnit;

public final class WorkerGuardTest {
    private static void check(boolean ok,String message) throws IOException {
        if(!ok) throw new IOException(message);
    }

    // A brand new process, full NoteOn + NoteOff, non-zero first block,
    // a quiet tail and a clean, finite exit after both negative cases.
    private static void recovered(ProcessBuilder cmd,File log) throws Exception {
        Process p=cmd.redirectError(log).start();
        try(WorkerGuard guard=new WorkerGuard(p,30000)) {
            DataInputStream in=guard.open("AYALIVE1");
            OutputStream out=p.getOutputStream();
            byte[] pcm=new byte[4096*4];
            for(int i=0;i<10;i++) {
                int command=i==0?'C':i==3?'-':'.';
                guard.arm("recovery packet",5000);
                out.write(command); out.flush();
                check(in.read()==i && in.read()==command,"bad recovery packet");
                in.readFully(pcm);
                int max=0;
                for(int pos=0;pos<pcm.length;pos+=2) {
                    int level=(short)((pcm[pos]&255)|(pcm[pos+1]<<8));
                    max=Math.max(max,Math.abs(level));
                }
                if(i==0) check(max>=100 && max<32767,"no recovered tone");
                if(i==9) check(max==0,"no recovered silence");
            }
            out.write('q'); out.flush();
            check(p.waitFor(10,TimeUnit.SECONDS) && p.exitValue()==0,"recovery exit");
            guard.check();
        }
    }

    public static void main(String[] args) throws Exception {
        File dir=Files.createTempDirectory("ayaori-guard").toFile();
        String host=new File(args[0]).getAbsolutePath(), plugin=new File(args[1]).getAbsolutePath();
        ProcessBuilder valid=new ProcessBuilder(host,plugin);
        ProcessBuilder missing=new ProcessBuilder(host,new File(dir,"absent.vst3").getAbsolutePath());
        if(args.length==3 && args[2].equals("--dexed")) {
            valid.command().add("--dexed");
            missing.command().add("--dexed");
        }
        FaultCheck.missing(missing,new File(dir,"missing.log"),30000);
        recovered(valid,new File(dir,"restart1.log"));
        System.out.println("MISSING_RECOVERY_OK rejected load; new process played and released C4");
        FaultCheck.stalled(valid,new File(dir,"stalled.log"),30000,650);
        recovered(valid,new File(dir,"restart2.log"));
        System.out.println("STALL_RECOVERY_OK timeout during blocked read; new process played and released C4");
    }
}
