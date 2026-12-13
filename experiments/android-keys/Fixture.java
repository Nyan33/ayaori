// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import android.content.Context;
import android.os.Process;
import android.system.Os;
import android.util.Log;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.*;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;
import java.util.zip.*;
import static dev.ayaoriqa.LocalChecks.*;

// Only signed APK assets are inputs. No network, permission request, external
// storage, editor, arbitrary intent paths or process-wide policy changes.
final class Fixture {
    static final String TAG="AyaoriKeys";
    final Context app;
    final File root,box;
    private final BooleanSupplier stopped;
    private final Consumer<String> status;
    private final byte[] buffer=new byte[65536];

    Fixture(Context context,BooleanSupplier cancel,Consumer<String> update) {
        app=context.getApplicationContext();
        root=new File(app.getFilesDir(),"rootfs");
        box=new File(app.getApplicationInfo().nativeLibraryDir,"libayaoribox.so");
        stopped=cancel;status=update;
    }
    private void running() throws IOException {require(!stopped.getAsBoolean(),"cancelled");}
    private String text(String asset) throws Exception {
        try(InputStream in=app.getAssets().open(asset);ByteArrayOutputStream bytes=new ByteArrayOutputStream()){
            PayloadCopy.entry(in,bytes,buffer,stopped);
            return new String(bytes.toByteArray(),StandardCharsets.UTF_8);
        }
    }
    private void populate(String abi,String folder) throws Exception {
        File source=local(root,"opt/wine/lib/wine/"+abi);
        File dest=local(root,"home/xuser/.wine/drive_c/windows/"+folder);
        File[] files=source.listFiles();
        require(files!=null && dest.isDirectory(),"missing "+folder);
        for(File file:files) {
            running();
            File dst=new File(dest,file.getName());
            if(file.isFile() && !dst.exists())Files.copy(file.toPath(),dst.toPath());
        }
        require(new File(dest,"kernel32.dll").isFile() && new File(dest,"ntdll.dll").isFile(),"incomplete prefix");
    }
    private void install() throws Exception {
        // This fixed lab owns no user projects. A cancelled installation may
        // leave only its own incomplete fixture. Never follow drive symlinks.
        if(root.exists())Files.walkFileTree(root.toPath(),new SimpleFileVisitor<Path>() {
            @Override public FileVisitResult visitFile(Path file,BasicFileAttributes a) throws IOException {
                Files.delete(file);return FileVisitResult.CONTINUE;
            }
            @Override public FileVisitResult postVisitDirectory(Path file,IOException failure) throws IOException {
                if(failure!=null)throw failure;
                Files.delete(file);return FileVisitResult.CONTINUE;
            }
        });
        require(root.mkdir(),"cannot create private fixture");
        long bytes=0,next=0;
        Set<String> modes=new HashSet<>(Arrays.asList(text("guest-modes.txt").split("\n")));
        require(modes.size()==3,"unexpected guest modes");
        try(ZipInputStream zip=new ZipInputStream(new BufferedInputStream(app.getAssets().open("payload.zip"),buffer.length))){
            for(ZipEntry item;(item=zip.getNextEntry())!=null;) {
                String name=item.getName();
                File f=local(root,name);
                f.getParentFile().mkdirs();
                require(f.createNewFile(),"duplicate fixture");
                boolean guest=modes.remove(name);
                try(OutputStream target=new FileOutputStream(f)) {
                    if(guest)Os.chmod(f.getPath(),0400);
                    bytes+=PayloadCopy.entry(zip,target,buffer,stopped);
                }
                // Only the three upstream x86-64 Wine loader inputs require
                // owner-execute metadata. All Android-native ELF stays in APK.
                if(guest)Os.chmod(f.getPath(),0500);
                if(bytes>=next) {
                    status.accept("Preparing Dexed   ·   "+(bytes>>20)+" MiB");
                    next=bytes+(24L<<20);
                }
            }
        }
        require(modes.isEmpty(),"missing guest input");
        try(BufferedReader list=new BufferedReader(new FileReader(local(root,"permissions.tsv")))) {
            for(String line;(line=list.readLine())!=null;) {
                running();
                String[] cells=line.split("\t");
                File dest=local(root,cells[1]);
                dest.getParentFile().mkdirs();
                if(cells[0].equals("d"))require(dest.isDirectory() || dest.mkdir(),"prefix directory");
                else if(cells[0].equals("n")) {
                    require(cells[1].equals("usr/bin/box64") && cells[2].equals(box.getName()),"unexpected host entry");
                    Os.symlink(box.getPath(),dest.getPath());
                } else {
                    require(cells[0].equals("l") && !cells[2].startsWith("/"),"invalid link");
                    String target=new File(dest.getParentFile(),cells[2]).getCanonicalPath();
                    String base=root.getCanonicalPath();
                    require(target.equals(base) || target.startsWith(base+File.separator),"link outside fixture");
                    Os.symlink(cells[2],dest.getPath());
                }
            }
        }
        status.accept("Preparing the Windows session");
        populate("x86_64-windows","system32");
        populate("i386-windows","syswow64");
    }
    ProcessBuilder prepare() throws Exception {
        int uid=Process.myUid();
        require(app.getPackageName().equals("dev.ayaorikeys") && app.getApplicationInfo().targetSdkVersion==35,
                "wrong lab package");
        try(BufferedReader in=new BufferedReader(new FileReader("/proc/self/status"))){
            credentials(in,uid);
        }
        require(box.isFile() && box.canExecute() && !box.canWrite(),"PackageManager runtime required");
        Log.i(TAG,"KEYS_APP uid="+uid+" cap=0 pid="+Process.myPid()+" target=35 native=readonly");
        String manifest=text("fixtures.sha256");
        // Package updates may relocate nativeLibraryDir. Never reuse a stale
        // symlink or a previous worker version after an upgrade.
        byte[] stamp=(manifest+box.getAbsolutePath()).getBytes(StandardCharsets.UTF_8);
        File marker=new File(root,".keys-installed");
        boolean installed=marker.isFile() && Arrays.equals(stamp,Files.readAllBytes(marker.toPath()));
        if(!installed)install();
        status.accept("Verifying Dexed and the audio worker");
        for(String line:manifest.split("\n")) {
            running();
            String[] fields=line.split("  ",2);
            File f=fields[1].equals("box64")?box:local(root,fields[1]);
            require(digest(f).equals(fields[0]),"fixture changed: "+fields[1]);
            Log.i(TAG,"KEYS_FILE "+line);
        }
        if(!installed)Files.write(marker.toPath(),stamp);
        Log.i(TAG,"KEYS_FIXTURE cached="+installed);
        running();
        return new ProcessBuilder("/system/bin/sh","-c",text("command.txt"),"keys",Integer.toString(uid),
                                  box.getPath(),root.getAbsolutePath()).directory(root);
    }
}
