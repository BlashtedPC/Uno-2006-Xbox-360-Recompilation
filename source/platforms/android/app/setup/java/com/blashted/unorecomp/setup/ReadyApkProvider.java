package com.blashted.unorecomp.setup;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import java.io.FileNotFoundException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;

/** Shares only a single completed APK, only through an explicit read grant. */
public final class ReadyApkProvider extends ContentProvider {
    static final String AUTHORITY="com.blashted.unorecomp.setup.apk";
    static final String MIME="application/vnd.android.package-archive";
    @Override public boolean onCreate() { return true; }

    private Path file(Uri uri) throws FileNotFoundException {
        if (!AUTHORITY.equals(uri.getAuthority()) || uri.getPathSegments().size()!=1 ||
            !SetupFiles.validApkName(uri.getLastPathSegment())) throw new FileNotFoundException();
        Path p=getContext().getFilesDir().toPath().resolve("ready").resolve(uri.getLastPathSegment());
        if (!Files.isRegularFile(p,LinkOption.NOFOLLOW_LINKS)) throw new FileNotFoundException();
        return p;
    }

    @Override public ParcelFileDescriptor openFile(Uri uri,String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(file(uri).toFile(),ParcelFileDescriptor.MODE_READ_ONLY);
    }
    @Override public String getType(Uri uri) { return MIME; }
    @Override public Cursor query(Uri uri,String[] projection,String selection,String[] args,String sort) {
        final Path p;
        try { p=file(uri); } catch (FileNotFoundException e) { return null; }
        String[] columns=projection==null ? new String[]{OpenableColumns.DISPLAY_NAME,OpenableColumns.SIZE} : projection;
        MatrixCursor c=new MatrixCursor(columns);
        Object[] row=new Object[columns.length];
        for (int i=0;i<columns.length;i++) {
            if (OpenableColumns.DISPLAY_NAME.equals(columns[i])) row[i]="UNO.apk";
            if (OpenableColumns.SIZE.equals(columns[i])) row[i]=p.toFile().length();
        }
        c.addRow(row);
        return c;
    }
    @Override public Uri insert(Uri uri,ContentValues values) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri uri,ContentValues values,String selection,String[] args) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri uri,String selection,String[] args) { throw new UnsupportedOperationException(); }
}

