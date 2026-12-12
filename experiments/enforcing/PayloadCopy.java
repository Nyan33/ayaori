// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.function.BooleanSupplier;

// The ZIP inflater may yield just a few hundred bytes per read. Coalesce
// those reads into the caller's single reusable block, not one write syscall
// per fragment or a new large buffer per file. Never read past entry EOF.
final class PayloadCopy {
    static long entry(InputStream in,OutputStream out,byte[] block,BooleanSupplier cancelled) throws IOException {
        if(block.length==0) throw new IllegalArgumentException("empty copy buffer");
        long count=0;
        int filled=0;
        for(;;) {
            if(cancelled.getAsBoolean()) throw new IOException("activity closed");
            int n=in.read(block,filled,block.length-filled);
            if(n==0) throw new IOException("payload read stalled");
            if(n>0) filled+=n;
            if(filled==block.length || n<0) {
                if(filled>0) {
                    if(cancelled.getAsBoolean()) throw new IOException("activity closed");
                    out.write(block,0,filled);
                    count+=filled;
                    filled=0;
                }
                if(n<0) return count;
            }
        }
    }
}
