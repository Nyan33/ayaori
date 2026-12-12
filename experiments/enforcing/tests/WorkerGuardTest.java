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

    // Use real OS pipes to exercise an absent header, a partial packet
    // and cancellation. Only this test process can be force-stopped.
    private static void helper(String mode) throws Exception {
        System.out.write('!');
        if(!mode.equals("startup")) System.out.write("AYALIVE1".getBytes("US-ASCII"));
        if(mode.equals("partial")) System.out.write(new byte[]{0,'.',0,0});
        System.out.flush();
        while(System.in.read()>=0) { /* wait for host EOF */ }
        if(mode.equals("unresponsive")) new java.util.concurrent.CountDownLatch(1).await();
    }

    private static void pipeFailure(String mode) throws Exception {
        String exe=System.getProperty("os.name").startsWith("Windows")?"java.exe":"java";
        String java=new File(new File(System.getProperty("java.home"),"bin"),exe).getAbsolutePath();
        Process p=new ProcessBuilder(java,"-cp",System.getProperty("java.class.path"),
                WorkerGuardTest.class.getName(),"--test-pipe",mode).start();
        try(WorkerGuard guard=new WorkerGuard(p,30000)) {
            check(p.getInputStream().read()=='!',"test process not ready");
            if(mode.equals("cancel")) {
                guard.open("AYALIVE1");
                guard.close();
                check(!guard.timedOut(),"cancel became a timeout");
            } else {
                guard.arm("test "+mode,350);
                try {
                    DataInputStream input=guard.open("AYALIVE1");
                    input.readFully(new byte[16386]);
                    throw new AssertionError("incomplete packet accepted");
                } catch(IOException expected) {
                    check(guard.timedOut(),"unexpected early EOF");
                }
            }
        }
        check(!p.isAlive(),"leaked test helper");
    }

    public static void main(String[] args) throws Exception {
        if(args.length==2 && args[0].equals("--test-pipe")) {
            helper(args[1]);
            return;
        }
        for(String mode:new String[]{"startup","partial","cancel","unresponsive"}) pipeFailure(mode);
        System.out.println("PIPE_GUARD_OK missing header, partial packet, lifecycle cancellation, ignored EOF");
        File dir=Files.createTempDirectory("ayaori-guard").toFile();
        String host=new File(args[0]).getAbsolutePath(), plugin=new File(args[1]).getAbsolutePath();
        ProcessBuilder valid=new ProcessBuilder(host,plugin);
        ProcessBuilder missing=new ProcessBuilder(host,new File(dir,"absent.vst3").getAbsolutePath());
        if(args.length>=3 && args[2].equals("--dexed")) {
            valid.command().add("--dexed");
            missing.command().add("--dexed");
        }
        if(args.length==4) {
            valid.command().add(0,args[3]);
            missing.command().add(0,args[3]);
        }
        FaultCheck.missing(missing,new File(dir,"missing.log"),30000,WorkerGuard::new);
        recovered(valid,new File(dir,"restart1.log"));
        System.out.println("MISSING_RECOVERY_OK rejected load; new process played and released C4");
        FaultCheck.stalled(valid,new File(dir,"stalled.log"),30000,650,WorkerGuard::new);
        recovered(valid,new File(dir,"restart2.log"));
        System.out.println("STALL_RECOVERY_OK timeout during blocked read; new process played and released C4");
    }
}
