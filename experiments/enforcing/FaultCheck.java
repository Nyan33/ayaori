// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.concurrent.TimeUnit;

// Isolated negative cases. A deliberate request/reply deadlock exercises
// timeout recovery without modifying or crashing a third-party plug-in.
final class FaultCheck {
    // The Activity must also own processes launched by the negative tests,
    // so onDestroy can stop them during a long Wine startup.
    interface Watcher {
        WorkerGuard watch(Process child,long timeout) throws IOException;
    }

    private static void check(boolean ok,String message) throws IOException {
        if(!ok) throw new IOException(message);
    }

    private static String trace(File log) throws IOException {
        check(log.length()>0 && log.length()<=262144,"invalid negative trace size");
        return new String(Files.readAllBytes(log.toPath()),StandardCharsets.UTF_8);
    }

    static void missing(ProcessBuilder command, File log, long startupMillis, Watcher owner) throws Exception {
        Process p=command.redirectError(log).start();
        try(WorkerGuard guard=owner.watch(p,startupMillis)) {
            check(p.waitFor(startupMillis+12000,TimeUnit.MILLISECONDS),"failed worker did not exit");
            guard.check();
            check(p.exitValue()!=0,"missing module accepted");
        }
        String text=trace(log);
        check(text.contains("FAIL: VST3 module load:") && !text.contains("IAudioProcessor ready"),
              "wrong failure for missing module");
    }

    static void stalled(ProcessBuilder command,File log,long startupMillis,long idleMillis,Watcher owner) throws Exception {
        Process p=command.redirectError(log).start();
        try(WorkerGuard guard=owner.watch(p,startupMillis)) {
            DataInputStream in=guard.open("AYALIVE1");
            OutputStream out=p.getOutputStream();
            out.write('.'); out.flush();
            check(in.read()==0 && in.read()=='.',"wrong initial sequence");
            byte[] block=new byte[4096*4];
            in.readFully(block);
            for(byte sample:block) check(sample==0,"expected initial silence");
            // Intentionally wait for a reply without a second request.
            // Neither side can make progress until the watchdog intervenes.
            guard.arm("deliberate stalled pipe",idleMillis);
            try {
                check(in.read()==-1,"unexpected second reply");
            } catch(IOException e) {
                if(!guard.timedOut()) throw e;
            }
            check(guard.timedOut() && p.waitFor(15000,TimeUnit.MILLISECONDS) &&
                  !p.isAlive() && p.exitValue()!=0,"watchdog failed to stop a stalled process");
        }
        check(trace(log).contains("IAudioProcessor ready"),"did not enter the real processor");
    }
}
