package com.blashted.unorecomp.setup;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import java.util.Locale;
import java.util.zip.Inflater;
import java.util.zip.Deflater;
import java.security.MessageDigest;
import java.io.ByteArrayOutputStream;

final class LocalUnoMenuAudio {
    private LocalUnoMenuAudio() {}
    static byte[] quietMenuBytes(Path path,String name) throws Exception {
        String lower=name.toLowerCase(Locale.ROOT);
        if(!lower.equals("game/menu_oval_xenon.swf") && !lower.equals("game/en_menu_oval_xenon.swf")) return null;
        if(Files.size(path)>82515 || Files.size(path)<8) return null;
        byte[] original=Files.readAllBytes(path);
        if (original[1]!='W' || original[2]!='S' || (original[0]!='C' && original[0]!='F') ||
            original[4]!=0x4b || original[5]!=0x42 || original[6]!=1 || original[7]!=0) return null;
        byte[] body;
        if(original[0]=='C') {
            Inflater inflater=new Inflater();
            try {
                inflater.setInput(original,8,original.length-8);
                byte[] read=new byte[82508]; int n=0;
                while(!inflater.finished() && n<read.length) {
                    int got=inflater.inflate(read,n,read.length-n);
                    if(got==0) break; n+=got;
                }
                if(!inflater.finished() || inflater.getRemaining()!=0) return null;
                body=Arrays.copyOf(read,n);
            } catch(java.util.zip.DataFormatException invalid) {return null;}
            finally {inflater.end();}
        } else body=Arrays.copyOfRange(original,8,original.length);
        if(body.length<=75666 || !LocalUnoPackage.hex(MessageDigest.getInstance("SHA-256").digest(body))
            .equals("b056931608561b7f5c7818d2f12edcaffd9a30cf714bb5ec85409b727c3866f0")) return null;
        body[75666]=0;
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        out.write(original,0,8);
        if(original[0]=='F') out.write(body);
        else {
            Deflater deflater=new Deflater(9);
            try {
                deflater.setInput(body); deflater.finish();
                byte[] b=new byte[16384];
                while(!deflater.finished()) {int n=deflater.deflate(b); if(n<=0) return null; out.write(b,0,n);}
            } finally {deflater.end();}
        }
        return out.toByteArray();
    }
}
