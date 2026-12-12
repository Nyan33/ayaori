// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.TimeUnit;

// Keep blocking I/O off the Activity thread. This watchdog covers the
// missing first byte and a stopped mid-packet worker, not just waitFor().
final class WorkerGuard implements AutoCloseable {
    private final Process child;
    private final long expiryGraceMillis;
    private final Thread watchdog;
    private String phase, expired;
    private long deadline;
    private boolean closed;

    WorkerGuard(Process child, long startupMillis) {
        this(child,startupMillis,4000);
    }
    WorkerGuard(Process child,long startupMillis,long expiryGraceMillis) {
        this.child=child;
        this.expiryGraceMillis=expiryGraceMillis;
        phase="startup";
        deadline=System.nanoTime()+TimeUnit.MILLISECONDS.toNanos(startupMillis);
        watchdog=new Thread(this::watch,"Ayaori-VST-watchdog");
        watchdog.setDaemon(true);
        watchdog.start();
    }

    synchronized void arm(String phase,long millis) throws IOException {
        check();
        if(closed || millis<=0) throw new IOException("invalid worker deadline");
        this.phase=phase;
        deadline=System.nanoTime()+TimeUnit.MILLISECONDS.toNanos(millis);
        notifyAll();
    }

    synchronized void check() throws IOException {
        if(expired!=null) throw new IOException("worker timeout: "+expired);
    }

    synchronized boolean timedOut() { return expired!=null; }

    private void watch() {
        synchronized(this) {
            for(;;) {
                if(closed) return;
                long left=deadline-System.nanoTime();
                if(left<=0) {
                    if(!child.isAlive()) return;
                    expired=phase;
                    break;
                }
                try { TimeUnit.NANOSECONDS.timedWait(this,left); }
                catch(InterruptedException ignored) { /* Re-check close and deadline. */ }
            }
        }
        stopChild();
    }

    private void stopChild() {
        if(!child.isAlive()) return;
        // A worker waiting for input can unwind through the normal VST3
        // lifecycle on EOF. Only terminate the owned child if it will not.
        try { child.getOutputStream().close(); }
        catch(IOException ignored) { /* Already closed or broken pipe. */ }
        try {
            if(child.waitFor(timedOut()?expiryGraceMillis:4000,TimeUnit.MILLISECONDS)) return;
            child.destroy();
            if(!child.waitFor(6,TimeUnit.SECONDS)) child.destroyForcibly();
        } catch(InterruptedException e) {
            child.destroyForcibly();
            Thread.currentThread().interrupt();
        }
    }

    // Wine may produce diagnostics before the signed worker header.
    // Once synchronized, all replies must be exact binary packets.
    DataInputStream open(String signature) throws IOException {
        DataInputStream in=new DataInputStream(new BufferedInputStream(child.getInputStream()));
        byte[] marker=signature.getBytes(StandardCharsets.US_ASCII);
        int matched=0;
        ByteArrayOutputStream preamble=new ByteArrayOutputStream();
        for(int i=0;i<65536;i++) {
            int b=in.read();
            if(b<0) throw new EOFException("EOF before worker ready: "+preamble.toString("UTF-8"));
            if(i<512) preamble.write(b);
            matched=b==marker[matched]?matched+1:(b=='A'?1:0);
            if(matched==marker.length) return in;
        }
        throw new IOException("missing worker signature");
    }

    @Override public void close() {
        boolean stop;
        synchronized(this) {
            if(closed) return;
            closed=true;
            stop=expired==null;
            notifyAll();
        }
        if(stop) stopChild();
        try { watchdog.join(expiryGraceMillis+8000); }
        catch(InterruptedException e) { Thread.currentThread().interrupt(); }
        if(child.isAlive()) child.destroyForcibly();
    }
}
