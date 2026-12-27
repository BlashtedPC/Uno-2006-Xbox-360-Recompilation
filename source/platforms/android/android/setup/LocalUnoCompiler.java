package com.blashted.unorecomp.setup;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.nio.file.StandardOpenOption;
import java.security.MessageDigest;
import java.util.LinkedHashMap;
import java.util.HashMap;
import java.util.HashSet;
import java.util.ArrayList;
import java.util.Map;
import org.json.JSONArray;
import org.json.JSONObject;

/** Private prototype. Uses only the pinned plan and already verified dependency tree. */
final class LocalUnoCompiler {
    private static final String PLAN_PIN="7f026092f17e927135435139a7d39bb3246db3ffee6a76e43612dac9ce1856f3";
    private LocalUnoCompiler() {}

    private static native String runTrusted(String driverName,String[] args,boolean link);

    static String compileInThisProcess(String driver,String[] args) {
        System.loadLibrary("uno_setup_compiler");
        return runTrusted(driver,args,false);
    }

    private static final class CompileTask {
        final String[] command, fallback; final Path output; final long sourceBytes;
        CompileTask(String[] command,String[] fallback,Path output,long bytes){this.command=command;this.fallback=fallback;this.output=output;this.sourceBytes=bytes;}
    }

    static Path build(android.content.Context context,byte[] plan,Path port,Path runtimeSources,Path build,Path sysroot,Path resourcePath,
            java.util.function.BiConsumer<Integer,Integer> progress,Runnable reusedObjects) throws Exception {
        if(plan==null || plan.length>1024*1024 || !matchesPin(plan)) throw new IOException("Wrong UNO Android build plan.");
        for(Path dir:new Path[]{port,runtimeSources,build,sysroot,resourcePath})
            if(!dir.isAbsolute() || !dir.toRealPath().equals(dir) || !Files.isDirectory(dir))
                throw new IOException("Could not verify the local build folders.");
        JSONObject recipe=new JSONObject(new String(plan,StandardCharsets.UTF_8));
        JSONArray units=recipe.getJSONArray("units");
        if(!"0.16.0".equals(recipe.getString("sdk")) || recipe.getInt("version")!=2 || recipe.getInt("api")!=29 ||
            !recipe.getString("abi").equals("arm64-v8a") || units.length()!=113)
            throw new IOException("UNO Android build plan does not match this app.");
        Map<String,Path> mounts=new LinkedHashMap<>();
        mounts.put("PORT",port); mounts.put("RUNTIME",runtimeSources); mounts.put("BUILD",build); mounts.put("SYSROOT",sysroot);
        for(String name:new String[]{"uno_2006_tu5_init.h","uno_2006_tu5_pch.h"}) {
            Path header=port.resolve("generated/default").resolve(name);
            if(!Files.isRegularFile(header,LinkOption.NOFOLLOW_LINKS)) throw new IOException("UNO generated header missing.");
            String include="#pragma clang system_header\n#ifdef __cplusplus\n#include \""+header+"\"\n#endif\n";
            Files.write(build.resolve(name+".wrapper"),include.getBytes(StandardCharsets.UTF_8),StandardOpenOption.CREATE_NEW);
        }
        System.loadLibrary("uno_setup_compiler");
        Path driver=resourcePath.resolve("clang++");
        // This title has exactly two groups with identical compiler flags in
        // each group. Cache headers built by this on-device compiler only.
        Map<String,Path> precompiled=new HashMap<>();
        HashSet<String> pchUnavailable=new HashSet<>();
        ArrayList<CompileTask> pending=new ArrayList<>();
        Path prebuiltMark=build.resolve("uno-handwritten-objects-v2.txt");
        boolean prebuilt=Files.isRegularFile(prebuiltMark,LinkOption.NOFOLLOW_LINKS);
        if(!prebuilt || (Files.size(prebuiltMark)!=3 || !new String(Files.readAllBytes(prebuiltMark), StandardCharsets.UTF_8).equals("48\n")))
            throw new IOException("Invalid Android prebuilt object marker.");
        int reused=0;
        ArrayList<Path> translatedObjects=new ArrayList<>(65);
        Path cache=null;
        String cacheKey=null;
        boolean warm=false, migrateCache=false;
        if(prebuilt) {
            for(int i=0;i<units.length();i++) {
                JSONObject unit=units.getJSONObject(i);
                if(!unit.getString("source").startsWith("@PORT@/generated/default/")) continue;
                Path object=build.resolve(unit.getString("object")).normalize();
                if(!object.startsWith(build.resolve("CMakeFiles")) || translatedObjects.contains(object) ||
                   !Files.isRegularFile(Paths.get(expand(unit.getString("source"),mounts)),LinkOption.NOFOLLOW_LINKS))
                    throw new IOException("Invalid generated compiler inputs.");
                Files.createDirectories(object.getParent());
                translatedObjects.add(object);
            }
            if(translatedObjects.size()!=65) throw new IOException("Unexpected translated object count.");
            // Process-owned cache; any unsupported filesystem or stale cache is a cold build.
            try {
                Path caches=context.getCacheDir().toPath();
                cache=caches.resolve("uno-generated-objects-sdk016.zip");
                Path sdk=build.resolve("rexglue-sdk");
                cacheKey=LocalUnoObjectCache.key(translatedRecipe(recipe),Paths.get(context.getApplicationInfo().sourceDir),
                      port,runtimeSources,sdk,sysroot,resourcePath);
                warm=LocalUnoObjectCache.restore(cache,cacheKey,translatedObjects);
            } catch(Exception ignored) {}
        }

        // Start binding before creating the precompiled header. Local LLVM
        // is reused for one lane once PCH work finishes.
        try (var workers=new CompilerLanes(context,warm ? 0 : workerCount(context))) {
        for(int i=0;i<units.length();i++) {
            JSONObject unit=units.getJSONObject(i);
            Path object=build.resolve(unit.getString("object")).normalize();
            if(!object.startsWith(build.resolve("CMakeFiles")))
                throw new IOException("Invalid UNO compiler output folder.");
            String sourceToken=unit.getString("source");
            boolean translated=sourceToken.startsWith("@PORT@/generated/default/");
            if(prebuilt && !translated) {
                if(!Files.isRegularFile(object,LinkOption.NOFOLLOW_LINKS) || Files.size(object)<64)
                    throw new IOException("Missing verified UNO app object.");
                ++reused;
                continue;
            }
            if(warm && translated) continue;
            if(Files.exists(object,LinkOption.NOFOLLOW_LINKS))
                throw new IOException("UNO compiler needs a fresh output folder.");
            Path source=Paths.get(expand(sourceToken,mounts));
            if(!Files.isRegularFile(source,LinkOption.NOFOLLOW_LINKS)) throw new IOException("Missing local compiler input.");
            Files.createDirectories(object.getParent());
            String[] flags=translated && prebuilt
                ? args(unit.getJSONArray("args"),mounts,"-resource-dir",resourcePath.toString(),"-g0",
                      "-ffile-prefix-map="+port+"=/local/uno/port",
                      "-ffile-prefix-map="+runtimeSources+"=/local/uno/runtime",
                      "-ffile-prefix-map="+build+"=/local/uno/build",
                      "-ffile-prefix-map="+sysroot+"=/local/uno/sysroot",
                      "-ffile-prefix-map="+resourcePath+"=/local/uno/resource")
                : args(unit.getJSONArray("args"),mounts,"-resource-dir",resourcePath.toString(),"-g0");
            // Guest units all include the same SDK PCH umbrella through their
            // generated function headers. The authenticated plan does not
            // contain -include, so explicitly create one optional local PCH.
            final String[] plainFlags=flags.clone();
            final boolean useGuestPch=translated && prebuilt && knownGuestFlags(unit.getJSONArray("args"));
            if(useGuestPch) {
                var withPch=new ArrayList<String>(java.util.Arrays.asList(flags));
                withPch.add("-include");withPch.add(build.resolve("uno_2006_tu5_pch.h.wrapper").toString());
                flags=withPch.toArray(new String[0]);
            }
            boolean pchUsed=false;
            int index=java.util.Arrays.asList(flags).indexOf("-include");
            if(index>=0 && index+1<flags.length) {
                String wrapper=flags[index+1];
                String group=String.join("\u0001",flags);
                Path pch=precompiled.get(group);
                if(pch==null && !pchUnavailable.contains(group)) {
                    pch=build.resolve("uno-headers-"+Paths.get(wrapper).getFileName()+".pch");
                    ArrayList<String> create=new ArrayList<>(java.util.Arrays.asList(flags));
                    create.remove(index+1); create.remove(index);
                    create.addAll(java.util.Arrays.asList("-x","c++-header","-c",wrapper,"-o",pch.toString()));
                    String precompile=runTrusted(driver.toString(),create.toArray(new String[0]),false);
                    if(precompile==null || !precompile.isEmpty() || !Files.isRegularFile(pch,LinkOption.NOFOLLOW_LINKS)
                            || Files.size(pch)==0) {
                        pchUnavailable.add(group);
                        Files.deleteIfExists(pch);
                        pch=null;
                    } else precompiled.put(group,pch);
                }
                if(pch!=null) {
                    flags[index]="-include-pch";
                    flags[index+1]=pch.toString();
                    pchUsed=true;
                } else if(useGuestPch) flags=plainFlags;
            }
            ArrayList<String> command=new ArrayList<>(java.util.Arrays.asList(flags));
            command.addAll(java.util.Arrays.asList("-c",source.toString(),"-o",object.toString()));
            String[] fallback=null;
            if(useGuestPch && pchUsed) {
                var plain=new ArrayList<>(java.util.Arrays.asList(plainFlags));
                plain.addAll(java.util.Arrays.asList("-c",source.toString(),"-o",object.toString()));
                fallback=plain.toArray(new String[0]);
            }
            pending.add(new CompileTask(command.toArray(new String[0]),fallback,object,Files.size(source)));
        }
        if(prebuilt && (reused!=48 || pending.size()!=(warm?0:65)))
            throw new IOException("Unexpected mix of UNO app objects and translated files.");
        if(warm) {
            reusedObjects.run();
        } else {
            // Start larger units earlier rather than leaving a single large
            // generated file at the tail when one worker is already idle.
            pending.sort(java.util.Comparator.comparingLong((CompileTask x)->x.sourceBytes).reversed());
            progress.accept(0,pending.size());
            workers.compile(driver,pending,progress);
        }
        Path result=build.resolve("libuno_2006.so");
        if(Files.exists(result,LinkOption.NOFOLLOW_LINKS)) throw new IOException("UNO linker needs a fresh output folder.");
        String[] linker=args(recipe.getJSONArray("link"),mounts,"-resource-dir",resourcePath.toString());
        for(int i=0;i<linker.length;i++)
            if(linker[i].equals("libuno_2006.so") && i>0 && linker[i-1].equals("-o")) linker[i]=result.toString();
        verifyResult(runTrusted(driver.toString(),linker,true),result,"Linking UNO");
        if((!warm || migrateCache) && cache!=null && cacheKey!=null)
            LocalUnoObjectCache.save(cache,cacheKey,translatedObjects);
        return result;
        }
    }

    private static int workerCount(android.content.Context context) {
        try {
            var manager=context.getSystemService(android.app.ActivityManager.class);
            if(manager==null) return 2;
            var info=new android.app.ActivityManager.MemoryInfo();
            manager.getMemoryInfo(info);
            return LocalUnoCompilePolicy.lanes(Runtime.getRuntime().availableProcessors(),
                info.totalMem,info.availMem,info.lowMemory);
        } catch(RuntimeException ignored) {return 2;}
    }

    private interface CompileInvocation {
        String compile(String driver,String[] args) throws Exception;
    }

    private static void compileOne(CompileTask job, Path driver, CompileInvocation compiler) throws Exception {
        try { compileAttempt(job,job.command,driver,compiler); }
        catch (CompilerWorkerClient.Unavailable unavailable) { throw unavailable; }
        catch (IOException failed) {
            if(job.fallback==null) throw failed;
            android.util.Log.w("UNOSetup","Optional PCH rejected; retrying this file with the verified ordinary command.");
            compileAttempt(job,job.fallback,driver,compiler);
        }
    }
    private static void compileAttempt(CompileTask job,String[] flags,Path driver,CompileInvocation compiler) throws Exception {
        // A crashed or timed-out worker may have written only part of its
        // object. Its unique attempt file is never considered complete.
        Path attempt=Files.createTempFile(job.output.getParent(),".uno-compile-",".tmp");
        try {
            String[] command=flags.clone();
            command[command.length-1]=attempt.toString();
            verifyResult(compiler.compile(driver.toString(),command),attempt,"Compiling UNO");
            Files.move(attempt,job.output,java.nio.file.StandardCopyOption.ATOMIC_MOVE);
        } finally {
            Files.deleteIfExists(attempt);
        }
    }

    private static final class CompilerLanes implements AutoCloseable {
        private final ArrayList<CompilerWorkerClient> clients=new ArrayList<>();

        CompilerLanes(android.content.Context context,int lanes) {
            var types=java.util.List.of(UnoCompileWorker.First.class,UnoCompileWorker.Second.class,
                                        UnoCompileWorker.Third.class);
            for(int i=0;i<lanes-1;i++) try {
                clients.add(new CompilerWorkerClient(context,types.get(i)));
            } catch(IOException failure) {
                android.util.Log.w("UNOSetup","Continuing with fewer compiler workers.",failure);
            }
        }

        void compile(Path driver,ArrayList<CompileTask> pending,
                     java.util.function.BiConsumer<Integer,Integer> progress) throws Exception {
            final var next=new java.util.concurrent.atomic.AtomicInteger();
            final var done=new java.util.concurrent.atomic.AtomicInteger();
            final var fatal=new java.util.concurrent.atomic.AtomicReference<Exception>();
            final var futures=new ArrayList<java.util.concurrent.Future<?>>();
            var pool=clients.isEmpty()?null:java.util.concurrent.Executors.newFixedThreadPool(clients.size());
            long started=System.nanoTime();
            try {
                if(pool!=null) for(var client:clients) futures.add(pool.submit(()->{
                    try {
                        if(next.get()>=pending.size() || fatal.get()!=null) return;
                        client.awaitReady();
                        drain(driver,pending,progress,next,done,fatal,client::compile);
                    } catch(CompilerWorkerClient.Unavailable unavailable) {
                        // A healthy worker continues instead of aborting every lane.
                        android.util.Log.w("UNOSetup","One compiler worker stopped; keeping the others running.",unavailable);
                    } catch(Exception failure) {fatal.compareAndSet(null,failure);}
                }));
                try {
                    drain(driver,pending,progress,next,done,fatal,LocalUnoCompiler::compileInThisProcess);
                } catch(Exception failure) {fatal.compareAndSet(null,failure);}
                for(var future:futures) future.get();
                if(fatal.get()!=null) throw fatal.get();
                for(var task:pending) if(!Files.isRegularFile(task.output,LinkOption.NOFOLLOW_LINKS)) {
                    compileOne(task,driver,LocalUnoCompiler::compileInThisProcess);
                    progress.accept(done.incrementAndGet(),pending.size());
                }
                android.util.Log.i("UNOSetup","Compile: "+done.get()+" files in "+
                    ((System.nanoTime()-started)/1_000_000)+" ms, "+(1+clients.size())+" lanes requested.");
            } finally {
                if(pool!=null) pool.shutdownNow();
            }
        }

        private static void drain(Path driver,ArrayList<CompileTask> pending,
                java.util.function.BiConsumer<Integer,Integer> progress,
                java.util.concurrent.atomic.AtomicInteger next, java.util.concurrent.atomic.AtomicInteger done,
                java.util.concurrent.atomic.AtomicReference<Exception> fatal, CompileInvocation invoke) throws Exception {
            for(int i;fatal.get()==null && (i=next.getAndIncrement())<pending.size();) {
                compileOne(pending.get(i),driver,invoke);
                synchronized(done) {progress.accept(done.incrementAndGet(),pending.size());}
            }
        }

        @Override public void close() {for(var client:clients) client.close();}
    }

    // The full plan is still authenticated independently. For reuse, only
    // translated compile commands matter; authored objects always relink.
    static byte[] translatedRecipe(JSONObject recipe) throws Exception {
        JSONArray data=new JSONArray().put("guest-cache-v4");
        data.put(recipe.getInt("version")).put(recipe.getInt("api")).put(recipe.getString("abi"));
        JSONArray units=recipe.getJSONArray("units");
        int guestCount=0;
        for(int i=0;i<units.length();i++) {
            JSONObject unit=units.getJSONObject(i);
            String source=unit.getString("source");
            if(source.startsWith("@PORT@/generated/default/")) {
                JSONArray flags=unit.getJSONArray("args");
                // The scoped cache is permitted only for this known dependency
                // closure. A future plan with additional includes builds cold.
                if(!knownGuestFlags(flags)) throw new IOException("Guest cache scope changed.");
                data.put(new JSONArray().put(source).put(unit.getString("object")).put(flags));
                ++guestCount;
            }
        }
        if(guestCount!=65) throw new IOException("Unexpected translated compile plan.");
        return data.toString().getBytes(StandardCharsets.UTF_8);
    }

    private static boolean knownGuestFlags(JSONArray flags) throws Exception {
        java.util.Set<String> allowed=java.util.Set.of("--target=aarch64-linux-android29","--sysroot=@SYSROOT@",
            "-std=c++23","-O2","-g0","-fPIC","-DNDEBUG","-DREX_PHYSICAL_OFFSET_IN_CODE=0",
            "-DREXGLUE_BUILD_CONFIG=\"Release\"","-I@PORT@/generated/default","-I@RUNTIME@/include",
            "-I@RUNTIME@/thirdparty/simde","-I@RUNTIME@/thirdparty/simde/simde",
            "-I@RUNTIME@/thirdparty/spdlog/include","-I@RUNTIME@/thirdparty/tomlplusplus/include");
        if(flags.length()!=allowed.size()) return false;
        java.util.HashSet<String> seen=new java.util.HashSet<>();
        for(int i=0;i<flags.length();i++) if(!allowed.contains(flags.getString(i)) || !seen.add(flags.getString(i))) return false;
        return seen.equals(allowed);
    }

    private static String expand(String value,Map<String,Path> mounts) {
        for(Map.Entry<String,Path> mount:mounts.entrySet())
            value=value.replace("@"+mount.getKey()+"@",mount.getValue().toString());
        return value;
    }

    private static String[] args(JSONArray flags,Map<String,Path> mounts,String... tail) throws Exception {
        String[] values=new String[flags.length()+tail.length];
        for(int i=0;i<flags.length();i++) values[i]=expand(flags.getString(i),mounts);
        System.arraycopy(tail,0,values,flags.length(),tail.length);
        return values;
    }

    private static void verifyResult(String diagnostic,Path file,String stage) throws IOException {
        if(diagnostic==null || !diagnostic.isEmpty() || !Files.isRegularFile(file,LinkOption.NOFOLLOW_LINKS) ||
            Files.size(file)==0) throw new IOException(stage+" did not finish. "+(diagnostic==null?"":diagnostic));
    }

    private static boolean matchesPin(byte[] data) throws Exception {
        byte[] pin=new byte[32];
        for(int i=0;i<32;i++) pin[i]=(byte)Integer.parseInt(PLAN_PIN.substring(2*i,2*i+2),16);
        return MessageDigest.isEqual(pin,MessageDigest.getInstance("SHA-256").digest(data));
    }
}
