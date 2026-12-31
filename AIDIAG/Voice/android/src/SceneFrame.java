package cn.s5.voice;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.ColorSpace;
import android.graphics.Matrix;
import android.media.ExifInterface;
import android.os.Build;
import android.util.Base64;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.util.Locale;

/** Offline input adapters. No network, file discovery or automatic use by the IMG1 receiver.
 * A fresh selection token must be issued for each question and invalidated on navigation.
 * Only use a verified full JPEG for playback. An embedded thumbnail has no matching EXIF. */
final class SceneFrame {
    final Bitmap bitmap;
    final String evidence;
    private final long selection;
    private final boolean album;

    private SceneFrame(long token, boolean album, Bitmap image, String data, boolean colorOK)
            throws IOException {
        if(token<=0)throw new IOException("未绑定提问");
        selection=token;
        this.album=album;
        bitmap=image;
        evidence=(album?"回放成片 JPEG，参数仅来自这张照片。":"拍前取景单帧，显示亮度可能与成片不同。")
                +data+" 图像为"+image.getWidth()+"×"+image.getHeight()+"缩略图。"
                +(colorOK?stats(image):"色彩或显示曲线未确认，只评价构图，不判断曝光或偏色。");
    }

    // Accept only a repacked NV12/NV16 frame, U then V, verified BT.601 limited range.
    // This describes the test input, not a claim about S5 monitor buffer layout.
    static SceneFrame live601(long token, int w, int h, boolean nv12, byte[] yc,
                              boolean verifiedStandard) throws IOException {
        if(w<2||h<2||w>768||h>768||((w|h)&1)!=0||yc==null||
                yc.length!=w*h+(nv12?w*h/2:w*h))throw new IOException("取景帧尺寸异常");
        int[] rgb=new int[w*h];
        for(int y=0;y<h;y++)for(int x=0;x<w;x++){
            int i=y*w+x, j=w*h+(nv12?y/2:y)*w+(x&~1);
            int l=298*((yc[i]&255)-16),u=(yc[j]&255)-128,v=(yc[j+1]&255)-128;
            rgb[i]=0xff000000|(channel(l+409*v)<<16)|(channel(l-100*u-208*v)<<8)|channel(l+516*u);
        }
        return new SceneFrame(token,false,Bitmap.createBitmap(rgb,w,h,Bitmap.Config.ARGB_8888),
                "",verifiedStandard);
    }

    private static int channel(int fixed){
        return Math.max(0,Math.min(255,(fixed+128)>>8));
    }

    static SceneFrame jpeg(long token,byte[] jpg,boolean verifiedStandard) throws IOException {
        return jpeg(token,jpg,jpg==null?0:jpg.length,verifiedStandard);
    }
    static SceneFrame jpeg(long token,byte[] jpg,int length,boolean verifiedStandard) throws IOException {
        if(Build.VERSION.SDK_INT<26||jpg==null||length<4||length>jpg.length||length>32*1024*1024||
                (jpg[0]&255)!=255||(jpg[1]&255)!=216||(jpg[length-2]&255)!=255||
                (jpg[length-1]&255)!=217)throw new IOException("需要完整 JPEG");
        BitmapFactory.Options opts=new BitmapFactory.Options();
        opts.inJustDecodeBounds=true;
        BitmapFactory.decodeByteArray(jpg,0,length,opts);
        int longest=Math.max(opts.outWidth,opts.outHeight);
        if(!"image/jpeg".equals(opts.outMimeType)||Math.min(opts.outWidth,opts.outHeight)<1||
                longest>8192)throw new IOException("不支持的照片尺寸");
        ExifInterface ex=new ExifInterface(new ByteArrayInputStream(jpg,0,length));
        int orient=ex.getAttributeInt(ExifInterface.TAG_ORIENTATION,1);
        if(orient==ExifInterface.ORIENTATION_UNDEFINED)orient=1;
        if(orient<1||orient>8)throw new IOException("照片方向异常");
        opts.inJustDecodeBounds=false;
        opts.inPreferredColorSpace=ColorSpace.get(ColorSpace.Named.SRGB);
        opts.inSampleSize=1;
        while(longest>1536*opts.inSampleSize)opts.inSampleSize*=2;
        Bitmap decoded=BitmapFactory.decodeByteArray(jpg,0,length,opts);
        if(decoded==null)throw new IOException("照片解码失败");
        int w=decoded.getWidth(),h=decoded.getHeight();
        float scale=Math.min(1f,768f/Math.max(w,h));
        Matrix m=new Matrix();
        m.setScale(scale,scale);
        if(orient==3||orient==4)m.postRotate(180);
        if(orient==5||orient==6)m.postRotate(90);
        if(orient==7||orient==8)m.postRotate(-90);
        if(orient==2||orient==4||orient==5||orient==7)m.postScale(-1,1);
        Bitmap small=Bitmap.createBitmap(decoded,0,0,w,h,m,true);
        StringBuilder meta=new StringBuilder();
        int iso=ex.getAttributeInt(ExifInterface.TAG_ISO_SPEED_RATINGS,-1);
        if(iso>0&&iso<=409600)meta.append(" ISO ").append(iso);
        value(meta,ex,ExifInterface.TAG_F_NUMBER,0.1,256," f/%.1f");
        value(meta,ex,ExifInterface.TAG_EXPOSURE_TIME,0.000001,3600," 快门%.6f秒");
        value(meta,ex,ExifInterface.TAG_EXPOSURE_BIAS_VALUE,-10,10," 补偿%+.2f EV");
        value(meta,ex,ExifInterface.TAG_FOCAL_LENGTH,0.1,10000," 焦距%.1fmm");
        int wb=ex.getAttributeInt(ExifInterface.TAG_WHITE_BALANCE,-1);
        if(wb==0||wb==1)meta.append(wb==0?" 自动白平衡":" 手动白平衡");
        boolean srgb=ex.getAttributeInt(ExifInterface.TAG_COLOR_SPACE,-1)==1;
        return new SceneFrame(token,true,small,meta.toString(),verifiedStandard&&srgb);
    }

    private static void value(StringBuilder s,ExifInterface ex,String key,double min,double max,String fmt){
        double v=ex.getAttributeDouble(key,Double.NaN);
        if(v>=min&&v<=max)s.append(String.format(Locale.ROOT,fmt,v));
    }

    private static String stats(Bitmap src){
        int w=src.getWidth(),h=src.getHeight();
        int[] row=new int[w];
        int black=0,white=0,red=0,green=0,blue=0;
        for(int y=0;y<h;y++){
            src.getPixels(row,0,w,0,y,w,1);
            for(int p:row){
                int r=p>>16&255,g=p>>8&255,b=p&255;
                if(r<=5&&g<=5&&b<=5)black++;
                if(r>=250&&g>=250&&b>=250)white++;
                if(r>=250)red++;
                if(g>=250)green++;
                if(b>=250)blue++;
            }
        }
        double k=100.0/(w*h);
        return String.format(Locale.ROOT," 缩图近黑(三通道≤5)%.1f%%，近白(三通道≥250)%.1f%%，"
                +"R/G/B 各自≥250 占比 %.1f%%/%.1f%%/%.1f%%。",black*k,white*k,red*k,green*k,blue*k);
    }

    // Called only after obtaining consent. Never forward the source file or arbitrary EXIF.
    String encoded(long current,boolean inAlbum)throws IOException{
        if(current!=selection||inAlbum!=album)throw new IOException("画面已切换");
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        if(!bitmap.compress(Bitmap.CompressFormat.JPEG,88,out))throw new IOException("缩图转换失败");
        return "data:image/jpeg;base64,"+Base64.encodeToString(out.toByteArray(),Base64.NO_WRAP);
    }
}
