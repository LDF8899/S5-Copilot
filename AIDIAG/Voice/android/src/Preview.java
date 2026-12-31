package cn.s5.voice;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Matrix;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Locale;
import android.util.Base64;
import java.io.ByteArrayOutputStream;
import java.io.IOException;

/** IMG2 is the embedded JPEG plus a small allowlist of capture settings. */
final class Preview {
    final Bitmap bitmap;
    final String url,settings,label;
    final SceneFrame selected;
    final long selection;
    private static final class JpegBuffer extends ByteArrayOutputStream {
        JpegBuffer(){super(32768);}
        SceneFrame decode(long token)throws IOException{
            return SceneFrame.jpeg(token,buf,count,false);
        }
    }
    Preview(java.io.InputStream in,long token)throws IOException{
        JpegBuffer bytes=new JpegBuffer();
        byte[] chunk=new byte[32768];
        for(int n;(n=in.read(chunk))!=-1;){
            if(n<=0||bytes.size()>32*1024*1024-n)throw new IOException("照片过大或读取失败");
            bytes.write(chunk,0,n);
        }
        selection=token;
        selected=bytes.decode(token);
        bitmap=selected.bitmap;
        settings=selected.evidence;
        label="手机选图";
        url=null;
    }
    private static String ratio(ByteBuffer b,boolean shutter){
        int a=b.getInt(),d=b.getInt();
        if(a<=0||d<=0)return "未知";
        if(shutter&&a<d&&d%a==0)return "1/"+(d/a);
        return new java.math.BigDecimal(a).divide(new java.math.BigDecimal(d),6,
            java.math.RoundingMode.HALF_UP).stripTrailingZeros().toPlainString();
    }
    Preview(byte[] frame)throws IOException{
        selected=null;selection=0;
        if(frame==null||frame.length<56||frame.length>12328)throw new IOException("缩略图异常");
        ByteBuffer b=ByteBuffer.wrap(frame).order(ByteOrder.LITTLE_ENDIAN);
        int iso=b.getInt(),orientation=b.getInt();
        settings=ratio(b,true)+" s   f/"+ratio(b,false)+"   ISO "+(iso>0?String.valueOf(iso):"未知")+"   "+ratio(b,false)+" mm";
        int number=b.getInt();
        label=String.format(Locale.ROOT,"%03d-%04d  %s",number/10000,number%10000,b.getInt()==1?"RW2":"JPG");
        BitmapFactory.Options bounds=new BitmapFactory.Options();
        bounds.inJustDecodeBounds=true;
        BitmapFactory.decodeByteArray(frame,40,frame.length-40,bounds);
        if(bounds.outWidth<=0||bounds.outHeight<=0||bounds.outWidth>1024||bounds.outHeight>1024||
           !"image/jpeg".equals(bounds.outMimeType))throw new IOException("预览尺寸异常");
        Bitmap source=BitmapFactory.decodeByteArray(frame,40,frame.length-40);
        if(source==null)throw new IOException("无法解码照片");
        Matrix m=new Matrix();
        if(orientation==6||orientation==8||orientation==3)m.setRotate(orientation==6?90:orientation==8?-90:180);
        bitmap=Bitmap.createBitmap(source,0,0,source.getWidth(),source.getHeight(),m,true);
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        if(!bitmap.compress(Bitmap.CompressFormat.PNG,100,out))throw new IOException("图片转换失败");
        url="data:image/png;base64,"+Base64.encodeToString(out.toByteArray(),Base64.NO_WRAP);
    }
    static final class Slot extends PhotoSlot<Preview> { }
}
