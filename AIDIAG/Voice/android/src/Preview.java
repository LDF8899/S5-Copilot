package cn.s5.voice;

import android.graphics.Bitmap;
import android.graphics.Color;
import android.util.Base64;
import java.io.ByteArrayOutputStream;
import java.io.IOException;

/** In-memory only. IMG1 carries one 3:2 landscape luma plane, no EXIF. */
final class Preview {
    final Bitmap bitmap;
    final String url;
    Preview(byte[] y)throws IOException{
        if(y==null||y.length!=144*96)throw new IOException("预览尺寸异常");
        int[] pixels=new int[y.length];
        for(int i=0;i<pixels.length;i++){
            int v=y[i]&255;
            pixels[i]=Color.rgb(v,v,v);
        }
        bitmap=Bitmap.createBitmap(pixels,144,96,Bitmap.Config.ARGB_8888);
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        if(!bitmap.compress(Bitmap.CompressFormat.PNG,100,out))throw new IOException("图片转换失败");
        url="data:image/png;base64,"+Base64.encodeToString(out.toByteArray(),Base64.NO_WRAP);
    }
    static final class Slot {
        private Preview current,approved;
        private long deadline;
        synchronized void replace(Preview next){
            current=next;approved=null;deadline=0;
        }
        synchronized Preview peek(){return current;}
        synchronized boolean approved(long now){
            if(now>=deadline)approved=null;
            return approved!=null;
        }
        synchronized boolean approve(Preview image,long now){
            if(image==null||image!=current)return false;
            approved=image;deadline=now+60000L;return true;
        }
        synchronized Preview take(long now){
            if(!approved(now))return null;
            Preview p=current;replace(null);return p;
        }
    }
}
