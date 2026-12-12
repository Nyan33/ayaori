// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;
import android.app.Activity;
import android.os.Bundle;
import android.os.Process;
import android.system.Os;
import android.util.Log;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.HashSet;
import java.util.concurrent.TimeUnit;
import java.util.zip.*;

public final class Proof extends Activity implements Runnable {
    private static final String TAG="AyaoriProof";
    private static void check(boolean ok,String msg) throws Exception {
        if(!ok) throw new IOException(msg);
    }
    public void run() {
        try {
            int uid=Process.myUid();
            File root=new File(getFilesDir(),"rootfs");
            File out=getExternalFilesDir(null);
            Log.i(TAG,"package="+getPackageName()+" target="+getApplicationInfo().targetSdkVersion+
                " UID="+uid+" PID="+Process.myPid()+" output="+out);
            check(uid>=10000 && uid<20000 && out!=null && root.mkdirs(),"clean app UID required");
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
                    if(cells[0].equals("n")) {
                        File installed=new File(libs,cells[2]);
                        check(installed.isFile() && !installed.canWrite(),"native library not installed");
                        Os.symlink(installed.getPath(),dest.getPath());
                    }
                    else Os.symlink(cells[2],dest.getPath());
                }
            }
            File log=new File(out,"app.log");
            // The test harness itself comes from the signed APK, not a writable script.
            ByteArrayOutputStream cmd=new ByteArrayOutputStream();
            try(InputStream in=getAssets().open("command.txt")) {
                int n;
                while((n=in.read(buf))!=-1) cmd.write(buf,0,n);
            }
            ProcessBuilder pb=new ProcessBuilder("/system/bin/sh","-c",
                new String(cmd.toByteArray(),StandardCharsets.UTF_8),"proof",out.getPath(),
                Integer.toString(uid),Integer.toString(Process.myPid()),box.getPath());
            pb.directory(root).redirectErrorStream(true).redirectOutput(log);
            java.lang.Process child=pb.start();
            if(!child.waitFor(900,TimeUnit.SECONDS)) {
                child.destroyForcibly();throw new IOException("timeout");
            }
            check(child.exitValue()==0,"test exit "+child.exitValue());
            Log.i(TAG,"TEST_OK");
        } catch(Throwable e) { Log.e(TAG,"TEST_FAILED "+e,e); }
    }
    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        if(b==null)new Thread(this).start();
    }
}
