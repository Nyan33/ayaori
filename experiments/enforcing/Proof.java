// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;
import android.app.Activity;
import android.os.Bundle;
import android.os.Process;
import android.system.Os;
import android.util.Log;
import android.util.Base64;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.security.MessageDigest;
import java.util.HashSet;
import java.util.concurrent.TimeUnit;
import java.util.zip.*;

public final class Proof extends Activity implements Runnable {
    private static final String TAG="AyaoriProof";
    private static void check(boolean ok,String msg) throws Exception {
        if(!ok) throw new IOException(msg);
    }
    // Mirror GameNative's matching Bionic prefix setup without overwriting
    // template files or packaging the PE trees twice in the APK.
    private static void populate(File root,String abi,String folder) throws Exception {
        File source=new File(root,"opt/wine/lib/wine/"+abi);
        File dest=new File(root,"home/xuser/.wine/drive_c/windows/"+folder);
        File[] files=source.listFiles();
        check(files!=null && dest.isDirectory(),"missing "+abi+" or "+folder);
        int copied=0;
        for(File src:files) {
            File dst=new File(dest,src.getName());
            if(!src.isFile() || dst.exists()) continue;
            Files.copy(src.toPath(),dst.toPath());
            copied++;
        }
        check(new File(dest,"kernel32.dll").isFile() &&
              new File(dest,"ntdll.dll").isFile(),"incomplete "+folder);
        Log.i(TAG,folder+" copied="+copied);
    }
    // Validate the canonical 44-byte PCM16 header emitted by the Windows
    // fixture before hashing the complete file, header included. This APK
    // does not contain reference WAVs or the expected output digests.
    private static String inspect(File file,boolean silence) throws Exception {
        check(file.length()==672044,"wrong WAV length: "+file);
        byte[] raw=Files.readAllBytes(file.toPath());
        ByteBuffer data=ByteBuffer.wrap(raw).order(ByteOrder.LITTLE_ENDIAN);
        check(new String(raw,0,4,StandardCharsets.US_ASCII).equals("RIFF") &&
              new String(raw,8,8,StandardCharsets.US_ASCII).equals("WAVEfmt ") &&
              new String(raw,36,4,StandardCharsets.US_ASCII).equals("data") &&
              data.getInt(4)==672036 && data.getInt(16)==16 &&
              data.getShort(20)==1 && data.getShort(22)==2 &&
              data.getInt(24)==48000 && data.getInt(28)==192000 &&
              data.getShort(32)==4 && data.getShort(34)==16 &&
              data.getInt(40)==672000,"bad PCM16 stereo header: "+file);
        data.position(44);
        int peak=0;
        while(data.hasRemaining()) peak=Math.max(peak,Math.abs((int)data.getShort()));
        check(silence ? peak==0 : peak>0 && peak<32767,"unexpected signal: "+file);
        byte[] hash=MessageDigest.getInstance("SHA-256").digest(raw);
        StringBuilder hex=new StringBuilder(64);
        for(byte b:hash) hex.append(Integer.toHexString((b&255)|256).substring(1));
        return "WAV "+file.getName()+" frames=168000 peak="+peak+" sha256="+hex;
    }
    // External storage may not have mounted yet. Stream only the fixed
    // test's diagnostics, not the WAVs. Stay below logcat's line length,
    // preserving CRLF and non-text bytes from the Windows console.
    private static void trace(File log) throws Exception {
        check(log.length()>0 && log.length()<=262144,"unexpected trace size");
        byte[] raw=Files.readAllBytes(log.toPath());
        for(int i=0;i<raw.length;i+=2048) {
            int n=Math.min(2048,raw.length-i);
            Log.i(TAG,"TRACE "+i+"/"+raw.length+" "+Base64.encodeToString(raw,i,n,Base64.NO_WRAP));
        }
    }
    public void run() {
        try {
            int uid=Process.myUid();
            File root=new File(getFilesDir(),"rootfs");
            Log.i(TAG,"package="+getPackageName()+" target="+getApplicationInfo().targetSdkVersion+
                " UID="+uid+" PID="+Process.myPid());
            check(uid>=10000 && uid<20000,"ordinary app UID required");
            check(root.mkdirs(),"clean private root required");
            byte[] buf=new byte[65536];
            HashSet<String> guestModes=new HashSet<>();
            try(BufferedReader list=new BufferedReader(new InputStreamReader(
                    getAssets().open("guest-modes.txt"),StandardCharsets.UTF_8))) {
                String line;
                while((line=list.readLine())!=null) guestModes.add(line);
            }
            try(ZipInputStream zip=new ZipInputStream(new BufferedInputStream(getAssets().open("payload.zip")))) {
                ZipEntry entry;
                while((entry=zip.getNextEntry())!=null) {
                    String name=entry.getName();
                    check(!name.startsWith("/") && !name.contains("../"),"bad payload path");
                    File file=new File(root,name);
                    file.getParentFile().mkdirs();
                    boolean wineInput=guestModes.remove(name);
                    try(OutputStream target=new FileOutputStream(file)) {
                        if(wineInput) Os.chmod(file.getPath(),0400);
                        int n;
                        while((n=zip.read(buf))!=-1) target.write(buf,0,n);
                    }
                    // Restore only the original guest S_IXUSR flag checked by
                    // Box64's FileExist(). These read-only x86-64 inputs are
                    // never commands to Android. Native code stays in the APK.
                    if(wineInput) Os.chmod(file.getPath(),0500);
                }
            }
            check(guestModes.isEmpty(),"missing guest input");
            File libs=new File(getApplicationInfo().nativeLibraryDir);
            File box=new File(libs,"libayaoribox.so");
            check(box.canExecute() && !box.canWrite(),"expected package-manager native executable");
            Log.i(TAG,"Box64 installed="+box+" readable="+box.canRead()+" writable="+box.canWrite());
            try(BufferedReader list=new BufferedReader(new FileReader(new File(root,"permissions.tsv")))) {
                String line;
                while((line=list.readLine())!=null) {
                    String[] cells=line.split("\t");
                    File dest=new File(root,cells[1]);
                    dest.getParentFile().mkdirs();
                    if(cells[0].equals("d")) {
                        check(dest.isDirectory() || dest.mkdirs(),"prefix directory");
                    }
                    else if(cells[0].equals("n")) {
                        File installed=new File(libs,cells[2]);
                        check(installed.isFile() && !installed.canWrite(),"native library not installed");
                        Os.symlink(installed.getPath(),dest.getPath());
                    }
                    else Os.symlink(cells[2],dest.getPath());
                }
            }
            populate(root,"x86_64-windows","system32");
            populate(root,"i386-windows","syswow64");
            File log=new File(getFilesDir(),"app.log");
            // The test harness itself comes from the signed APK, not a writable script.
            ByteArrayOutputStream cmd=new ByteArrayOutputStream();
            try(InputStream in=getAssets().open("command.txt")) {
                int n;
                while((n=in.read(buf))!=-1) cmd.write(buf,0,n);
            }
            ProcessBuilder pb=new ProcessBuilder("/system/bin/sh","-c",
                new String(cmd.toByteArray(),StandardCharsets.UTF_8),"proof",
                Integer.toString(uid),Integer.toString(Process.myPid()),box.getPath());
            pb.directory(root).redirectErrorStream(true).redirectOutput(log);
            java.lang.Process child=pb.start();
            if(!child.waitFor(1500,TimeUnit.SECONDS)) {
                child.destroyForcibly();throw new IOException("timeout");
            }
            trace(log);
            check(child.exitValue()==0,"test exit "+child.exitValue());
            for(String pass:new String[]{"replay","silent","repeat"}) {
                String result=inspect(new File(root,"work/"+pass+".wav"),pass.equals("silent"));
                Log.i(TAG,result);
            }
            Log.i(TAG,"TEST_OK");
        } catch(Throwable e) { Log.e(TAG,"TEST_FAILED "+e,e); }
    }
    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        if(b==null)new Thread(this).start();
    }
}
