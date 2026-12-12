// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.*;
import java.security.MessageDigest;
import java.util.*;
import java.util.zip.*;

public final class PayloadCopyTest {
    private static void check(boolean ok) {
        if(!ok) throw new AssertionError("payload bytes or block count changed");
    }
    private static class Sink extends OutputStream {
        final MessageDigest hash;
        int writes;
        long bytes;
        Sink() throws Exception { hash=MessageDigest.getInstance("SHA-256"); }
        public void write(int one) { throw new AssertionError("unexpected byte write"); }
        public void write(byte[] buffer,int offset,int size) {
            if(size<=0) throw new AssertionError("invalid write");
            hash.update(buffer,offset,size);
            writes++;
            bytes+=size;
        }
    }
    private static void fragmented() throws Exception {
        byte[] scratch=new byte[65536];
        for(int size:new int[]{0,1,7,65535,65536,65537,131072,131099}) {
            byte[] data=new byte[size];
            new Random(size).nextBytes(data);
            InputStream in=new ByteArrayInputStream(data) {
                public synchronized int read(byte[] b,int off,int len) {
                    if(len<=0) throw new AssertionError("unbounded read");
                    return super.read(b,off,Math.min(len,53));
                }
            };
            Sink out=new Sink();
            check(PayloadCopy.entry(in,out,scratch,()->false)==size);
            check(out.bytes==size && out.writes==(size+65535)/65536);
            check(Arrays.equals(out.hash.digest(),MessageDigest.getInstance("SHA-256").digest(data)));
        }
        Sink out=new Sink();
        int[] checks={0};
        try {
            PayloadCopy.entry(new ByteArrayInputStream(scratch),out,scratch,()->++checks[0]>1);
            throw new AssertionError("cancelled copy succeeded");
        } catch(IOException expected) { check(out.writes==0); }
        InputStream stalled=new ByteArrayInputStream(scratch) {
            public int read(byte[] b,int off,int len) { return 0; }
        };
        try {
            PayloadCopy.entry(stalled,out,scratch,()->false);
            throw new AssertionError("stalled input succeeded");
        } catch(IOException expected) { check(out.writes==0); }
    }

    private static Sink unpack(InputStream source,boolean coalesce) throws Exception {
        byte[] block=new byte[65536];
        Sink out=new Sink();
        try(ZipInputStream zip=new ZipInputStream(new BufferedInputStream(source,coalesce?65536:8192))) {
            ZipEntry entry;
            while((entry=zip.getNextEntry())!=null) {
                long before=out.bytes;
                int origin=out.writes;
                if(coalesce) {
                    long count=PayloadCopy.entry(zip,out,block,()->false);
                    check(out.writes-origin==(count+65535)/65536);
                    check(count==out.bytes-before);
                } else {
                    int n;
                    while((n=zip.read(block))!=-1) out.write(block,0,n);
                }
                check(out.bytes-before==entry.getSize());
            }
        }
        return out;
    }
    private static void compare(InputStream a,InputStream b) throws Exception {
        Sink old=unpack(a,false), now=unpack(b,true);
        check(old.bytes>0 && old.bytes==now.bytes && Arrays.equals(old.hash.digest(),now.hash.digest()));
        check(now.writes<=old.writes);
        System.out.println("PAYLOAD_COPY_OK bytes="+now.bytes+" previousWrites="+old.writes+" writes="+now.writes);
    }
    public static void main(String[] args) throws Exception {
        fragmented();
        ByteArrayOutputStream data=new ByteArrayOutputStream();
        try(ZipOutputStream zip=new ZipOutputStream(data)) {
            for(int i=0;i<5;i++) {
                zip.putNextEntry(new ZipEntry("entry"+i));
                byte[] entry=new byte[i*65535];
                new Random(i).nextBytes(entry);
                zip.write(entry);
                zip.closeEntry();
            }
        }
        byte[] packed=data.toByteArray();
        compare(new ByteArrayInputStream(packed),new ByteArrayInputStream(packed));
        try {
            unpack(new ByteArrayInputStream(packed,0,packed.length/2),true);
            throw new AssertionError("accepted partial compressed data");
        } catch(IOException expected) { /* truncated entry */ }
        if(args.length==1) compare(new FileInputStream(args[0]),new FileInputStream(args[0]));
    }
}
