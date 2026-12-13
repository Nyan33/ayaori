// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;
import java.io.*;
import java.security.*;
import java.util.Arrays;

final class LocalChecks {
    static void require(boolean flag,String why) throws IOException {
        if(!flag)throw new IOException(why);
    }
    static void credentials(BufferedReader status,int uid) throws IOException {
        require(uid>=0 && uid%100000>=10000 && uid%100000<20000,"expected an ordinary app UID");
        boolean owner=false,zero=false;
        for(String line;(line=status.readLine())!=null;) {
            if(line.startsWith("Uid:")) {
                String[] ids=line.substring(4).trim().split("\\s+");
                require(!owner && ids.length==4,"invalid UID fields");
                for(String id:ids)require(Integer.toString(uid).equals(id),"unexpected UID");
                owner=true;
            }
            if(line.startsWith("CapEff:")) {
                require(!zero && line.substring(7).trim().matches("0+"),"unexpected capabilities");
                zero=true;
            }
        }
        require(owner && zero,"missing process credentials");
    }
    static String digest(File path) throws Exception {
        MessageDigest sha=MessageDigest.getInstance("SHA-256");
        byte[] block=new byte[65536];
        try(InputStream in=new FileInputStream(path)) {
            int n;
            while((n=in.read(block))!=-1)sha.update(block,0,n);
        }
        StringBuilder hex=new StringBuilder(64);
        for(byte b:sha.digest())hex.append(Integer.toHexString((b&255)|256).substring(1));
        return hex.toString();
    }
    static File local(File root,String path) throws IOException {
        require(!path.isEmpty() && !path.startsWith("/") && !path.contains("\\") &&
                !Arrays.asList(path.split("/",-1)).contains(".."),"invalid payload path");
        File file=new File(root,path);
        require(file.getCanonicalPath().startsWith(root.getCanonicalPath()+File.separator),
                "payload outside app storage");
        return file;
    }
}
