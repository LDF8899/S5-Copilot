package cn.s5.voice;
import org.json.*;
import android.graphics.Bitmap;
import android.media.ExifInterface;
import java.io.*;
import java.util.Arrays;
import java.nio.charset.StandardCharsets;

/** Fixture-only checks on ART against the compiled APK. No Android app state or HTTP. */
public class ApiTest {
    static void check(boolean b){if(!b)throw new AssertionError();}
    static String str(byte[] a){return new String(a,StandardCharsets.UTF_8);}
    static void scenes()throws Exception{
        byte[] pair={81,81,41,41,81,81,41,41,90,(byte)240,(byte)240,110};
        SceneFrame live=SceneFrame.live601(1,4,2,true,pair,true);
        check((live.bitmap.getPixel(0,1)&0xffffff)==0xff0000);
        check((live.bitmap.getPixel(2,0)&0xffffff)==0x0000ff);
        check(live.evidence.contains("50.0%/0.0%/50.0%"));
        byte[] full=Arrays.copyOf(pair,16);
        Arrays.fill(full,12,16,(byte)128);
        SceneFrame log=SceneFrame.live601(2,4,2,false,full,false);
        check((log.bitmap.getPixel(0,1)&0xffffff)==0x4c4c4c);
        check(log.evidence.contains("只评价构图")&&!log.evidence.contains("占比"));
        try{SceneFrame.live601(1,4,2,false,pair,true);throw new AssertionError();}catch(IOException ok){}
        try{DeepSeek.sceneChat("?",live,1,true);throw new AssertionError();}catch(IOException ok){}
        check(str(DeepSeek.sceneChat("?",live,1,false)).contains("拍前取景"));
        System.out.println("PASS synthetic NV12/NV16 red-blue order, row stride, unknown curve & mode change");
        Bitmap src=Bitmap.createBitmap(1200,800,Bitmap.Config.ARGB_8888);
        src.eraseColor(0xffefefef);
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        check(src.compress(Bitmap.CompressFormat.JPEG,95,out));
        byte[] clean=out.toByteArray();
        SceneFrame plain=SceneFrame.jpeg(3,clean,true);
        check(!plain.evidence.contains("ISO")&&plain.evidence.contains("只评价构图"));
        byte[] original=withExif(clean);
        check(Receiver.meterHello(true,false).equals("S5L4"));
        check(Receiver.meterHello(false,false).equals("S5M4"));
        Preview phone=new Preview(new ByteArrayInputStream(original),7);
        check(phone.bitmap.getWidth()==512&&phone.bitmap.getHeight()==768);
        String payload=str(DeepSeek.photoChat("构图",phone));
        check(payload.contains("ISO 400")&&payload.contains("只评价构图")&&!payload.contains("private-artist"));
        try{new Preview(new ByteArrayInputStream(new byte[80]),8);throw new AssertionError();}catch(IOException ok){}
        System.out.println("PASS v4 camera handshake, local JPEG selection and bounded review");
        ExifInterface originalMeta=new ExifInterface(new ByteArrayInputStream(original));
        check("private-artist".equals(originalMeta.getAttribute(ExifInterface.TAG_ARTIST)));
        check(originalMeta.getAttribute(ExifInterface.TAG_GPS_LATITUDE)!=null);
        check(SceneFrame.jpeg(4,original,false).evidence.contains("只评价构图"));
        SceneFrame album=SceneFrame.jpeg(4,original,true);
        check(album.bitmap.getWidth()==512&&album.bitmap.getHeight()==768);
        String evidence=album.evidence;
        System.out.println(evidence);
        check(evidence.contains("ISO 400")&&evidence.contains("f/2.8")&&evidence.contains("0.004000秒")
                &&evidence.contains("50.0mm")&&evidence.contains("-0.33 EV")&&evidence.contains("自动白平衡")
                &&evidence.contains("近黑"));
        try{DeepSeek.sceneChat("?",album,5,true);throw new AssertionError();}catch(IOException ok){}
        try{SceneFrame.jpeg(4,Arrays.copyOf(original,original.length-2),true);throw new AssertionError();}catch(IOException ok){}
        String request=str(DeepSeek.sceneChat("拍得怎么样",album,4,true));
        check(request.contains("回放成片")&&!request.contains("private-artist"));
        String uri=new JSONObject(request).getJSONArray("messages").getJSONObject(1)
            .getJSONArray("content").getJSONObject(1).getJSONObject("image_url").getString("url");
        check(uri.startsWith("data:image/jpeg;base64,"));
        byte[] thumb=android.util.Base64.decode(uri.split(",")[1],android.util.Base64.DEFAULT);
        ExifInterface stripped=new ExifInterface(new ByteArrayInputStream(thumb));
        check(stripped.getAttribute(ExifInterface.TAG_ARTIST)==null
                &&stripped.getAttribute(ExifInterface.TAG_GPS_LATITUDE)==null
                &&stripped.getAttribute(ExifInterface.TAG_ISO_SPEED_RATINGS)==null);
        System.out.println("PASS JPEG EXIF whitelist, orientation, thumbnail metadata stripping, stale selection");
    }
    // Minimal TIFF with IFD0 at 8, ExifIFD at 62, GPS at 164, value area at 194.
    static void entry(java.nio.ByteBuffer b,int tag,int type,int n,int value){
        b.putShort((short)tag).putShort((short)type).putInt(n).putInt(value);
    }
    static byte[] withExif(byte[] jpeg){
        java.nio.ByteBuffer b=java.nio.ByteBuffer.allocate(265).order(java.nio.ByteOrder.LITTLE_ENDIAN);
        b.putShort((short)0x4949).putShort((short)42).putInt(8).putShort((short)4);
        entry(b,0x112,3,1,6);entry(b,0x13b,2,15,250);
        entry(b,0x8769,4,1,62);entry(b,0x8825,4,1,164);
        b.putInt(0).putShort((short)8);
        entry(b,0x829a,5,1,194);entry(b,0x829d,5,1,202);
        entry(b,0x8827,3,1,400);entry(b,0x9204,10,1,210);
        entry(b,0x920a,5,1,218);entry(b,0xa001,3,1,1);
        entry(b,0xa002,4,1,1200);entry(b,0xa403,3,1,0);
        b.putInt(0).putShort((short)2);
        entry(b,1,2,2,'N');entry(b,2,5,3,226);b.putInt(0);
        b.putInt(1).putInt(250).putInt(28).putInt(10).putInt(-1).putInt(3).putInt(50).putInt(1);
        b.putInt(30).putInt(1).putInt(0).putInt(1).putInt(0).putInt(1);
        b.put("private-artist".getBytes(StandardCharsets.US_ASCII)).put((byte)0);
        return java.nio.ByteBuffer.allocate(jpeg.length+10+b.capacity())
                .putShort((short)0xffd8).putShort((short)0xffe1).putShort((short)(8+b.capacity()))
                .putInt(0x45786966).putShort((short)0).put(b.array()).put(jpeg,2,jpeg.length-2).array();
    }
    public static void main(String[] args)throws Exception{
        for(LinkPhase p:LinkPhase.values())check(p.hint.contains("长按 Q")==(p==LinkPhase.READY));
        check(LinkPhase.CHECK.failure(new EOFException()).equals("配对未完成"));
        check(LinkPhase.CHECK.failure(new java.net.SocketTimeoutException()).equals("配对确认超时"));
        check(LinkPhase.SOCKET.failure(new IOException()).equals("未连上机身助手"));
        check(LinkPhase.READY.failure(new EOFException()).equals("会话已中断"));
        check(LinkPhase.WIFI.failure(new CameraWifi.Problem("热点不可用")).equals("热点不可用"));
        scenes();
        byte[] wav=Arrays.copyOf(Receiver.wav(96000),96044);
        Arrays.fill(wav,44,wav.length,(byte)7);
        File f=new File(args[0],"dummy.wav");
        try{
            try(FileOutputStream out=new FileOutputStream(f)){out.write(wav);}
            byte[] body=DeepSeek.form(f,"s5test");
            String header="--s5test\r\nContent-Disposition: form-data; name=\"file\"; filename=\"voice.wav\"\r\nContent-Type: audio/wav\r\n\r\n";
            check(str(body).startsWith(header)&&str(body).endsWith("\r\n--s5test--\r\n"));
            check(Arrays.equals(wav,Arrays.copyOfRange(body,header.length(),header.length()+wav.length)));
        }finally{f.delete();}
        String q=DeepSeek.parse(DeepSeek.bytes("{\"text\":\"上海明天天气？\",\"duration_ms\":900}"),true);
        JSONObject req=new JSONObject(str(DeepSeek.chat(q,"")));
        check("deepseek-flash".equals(req.getString("model")));
        check("deepseek_web_search".equals(req.getJSONArray("tools").getJSONObject(0).getString("type")));
        check(q.equals(req.getJSONArray("messages").getJSONObject(1).getString("content")));
        JSONObject shot=new JSONObject(str(DeepSeek.chat("怎么拍人像","{\"st\":10,\"fps\":25}")));
        check(!shot.has("tools"));
        check(shot.getJSONArray("messages").getJSONObject(1).getString("content").contains("V-Log"));
        String a=DeepSeek.parse(DeepSeek.bytes("{\"choices\":[{\"message\":{\"content\":\" **逆光**\\n建议补光。\"}}]}"),false);
        check("逆光 建议补光。".equals(str(Receiver.display(a))));
        try{DeepSeek.parse(DeepSeek.bytes("{\"text\":\"\"}"),true);throw new AssertionError();}catch(DeepSeek.Problem ok){}
        check(DeepSeek.error(401,"").contains("密钥")&&DeepSeek.error(402,"").contains("余额"));
        System.out.println("PASS ASR multipart, transcript, search selection, chat JSON, display, empty response and 401/402");
        check(SpeechAudio.wave(wav).length==96000);
        wav[34]=8;
        try{SpeechAudio.wave(wav);throw new AssertionError();}catch(IllegalArgumentException ok){}
        byte[] pcm=SpeechAudio.convert(new byte[1100000],24000,1,0,1100000);
        int at=0,parts=0;
        while(at<pcm.length){int n=SpeechAudio.part(pcm,at,parts);check(n>0&&n<=288000);at+=n;parts++;}
        check(at==1920000&&parts<=8);
        System.out.println("PASS TTS WAV validation, 24k to 48k, 20 second limit and chunk bounds");
        check(SpeechAudio.afterPause(pcm,0)==11520);
        pcm[6000]=80;check(SpeechAudio.afterPause(pcm,0)==6000);
        for(boolean wpa3:new boolean[]{true,false}){
            android.net.NetworkRequest wifiReq=CameraWifi.request("S5_TEST","test12345678",wpa3);
            check(wifiReq.hasTransport(android.net.NetworkCapabilities.TRANSPORT_WIFI));
            check(!wifiReq.hasCapability(android.net.NetworkCapabilities.NET_CAPABILITY_INTERNET));
        }
        System.out.println("PASS quiet pause compensation and WPA2/WPA3 Wi-Fi-only network requests");
        System.out.println("PASS connection phases, pairing failure and timeout hints");
        Bitmap sample=Bitmap.createBitmap(160,120,Bitmap.Config.ARGB_8888);
        sample.eraseColor(0xffcc3311);
        ByteArrayOutputStream jpeg=new ByteArrayOutputStream();
        check(sample.compress(Bitmap.CompressFormat.JPEG,90,jpeg));
        byte[] pixels=java.nio.ByteBuffer.allocate(40+jpeg.size()).order(java.nio.ByteOrder.LITTLE_ENDIAN)
            .putInt(640).putInt(6).putInt(1).putInt(125).putInt(28).putInt(10)
            .putInt(50).putInt(1).putInt(1000123).putInt(1).put(jpeg.toByteArray()).array();
        byte[] request=java.nio.ByteBuffer.allocate(20+pixels.length+16384).order(java.nio.ByteOrder.LITTLE_ENDIAN)
            .putInt(0x31524250).putInt(7).putInt(3).putInt(pixels.length).putInt(16384).put(pixels).array();
        PlaybackPacket review=PlaybackPacket.read(new DataInputStream(new ByteArrayInputStream(request)));
        check(review.number==1000123&&review.token==7&&review.generation==3);
        Preview first=new Preview(review.image);
        review.discard();
        System.out.println("PASS PB03 real 160x120 JPEG and PCM decoded on Android");
        check(first.url.startsWith("data:image/png;base64,"));
        byte[] pbytes=android.util.Base64.decode(first.url.split(",")[1],android.util.Base64.DEFAULT);
        android.graphics.Bitmap img=android.graphics.BitmapFactory.decodeByteArray(pbytes,0,pbytes.length);
        check(img!=null&&img.getWidth()==120&&img.getHeight()==160&&
            android.graphics.Color.red(img.getPixel(5,5))>190&&android.graphics.Color.blue(img.getPixel(5,5))<30);
        check(first.label.equals("100-0123  RW2")&&first.settings.contains("1/125 s")&&first.settings.contains("f/2.8"));
        try{new Preview(new byte[144*96]);throw new AssertionError();}catch(IOException expected){}
        try{new Preview(new byte[12]);throw new AssertionError();}catch(IOException expected){}
        Preview.Slot slot=new Preview.Slot();
        slot.replace(first);check(slot.reserve(10)==null);
        check(slot.approve(first,100)&&slot.reserve(60100)==null);
        check(slot.approve(first,60200));
        Preview next=new Preview(pixels);
        slot.replace(next);check(!slot.approve(first,60300)&&slot.reserve(60400)==null);
        check(slot.approve(next,60500)&&slot.reserve(60600)==next&&slot.reserve(60700)==null);
        slot.finish(next);check(slot.peek()==null);
        JSONObject pic=new JSONObject(str(DeepSeek.photoChat("构图如何",next)));
        check(pic.toString().contains("ISO 640")&&!pic.toString().contains("100-0123"));
        JSONArray blocks=pic.getJSONArray("messages").getJSONObject(1).getJSONArray("content");
        check(blocks.length()==2&&blocks.getJSONObject(0).getString("text").equals("构图如何"));
        check(blocks.getJSONObject(1).getJSONObject("image_url").getString("url").equals(next.url));
        check(!str(DeepSeek.chat("构图如何","")).contains("data:image"));
        System.out.println("PASS preview PNG roundtrip, expiry, replacement, one-use consent & multimodal payload");
        if(args.length>1){
            String[] places={"左上","右上","右下","左下","中央","全黑"};
            try(BufferedReader r=new BufferedReader(new FileReader(args[1]))){
                for(int i=0;i<6;i++){
                    String raw=r.readLine();
                    Meter m=new Meter(FieldLog.clean(raw),"fixture");
                    check(m.valid&&m.area.startsWith(places[i]));
                    check(i==5?m.peak==0:m.dominance>=80);
                    check(m.values[2].equals("400")&&m.values[1].equals("1/800s"));
                    String prompt=DeepSeek.describe(raw);
                    check(prompt.contains(places[i])&&!prompt.contains("AWB")&&!prompt.contains("帧率")&&!prompt.contains("对焦框"));
                    System.out.println("PASS DC-S5 "+(i+9)+" "+m.area+" peak="+m.peak+" strongest="+m.dominance+"%");
                }
            }
        }
        check(DeepSeek.describe("{invalid-SECRET").isEmpty());
        JSONObject snapshot=new JSONObject().put("av",720).put("ev",-256).put("isox",400)
            .put("seq",3).put("probe",new String(new char[92]).replace('\0','0'))
            .put("z",new String(new char[576]).replace('\0','a'))
            .put("question","NOT_FOR_LOGS").put("password","NOT_FOR_LOGS");
        JSONObject sanitized=FieldLog.clean(snapshot.toString());
        check(!sanitized.toString().contains("NOT_FOR_LOGS")&&sanitized.getInt("ev")==-256);
        Meter flat=new Meter(sanitized,"test");
        check(flat.area.equals("明暗接近")&&flat.dominance==0);
        check(!new Meter(new JSONObject(),"test").valid);
        check(sanitized.getString("probe").length()==92&&sanitized.getString("z").length()==576);
        try{FieldLog.clean("{\"z\":\"01\"}");throw new AssertionError();}catch(JSONException expected){}
        check(FieldLog.clean("{}").getString("z").isEmpty());
        check(FieldLog.usage(new JSONObject()).isNull("prompt_tokens"));
        JSONObject stat=FieldLog.usage(new JSONObject("{\"usage\":{\"prompt_tokens\":40,\"prompt_cache_hit_tokens\":10,\"secret\":1}}"));
        check(stat.getInt("prompt_tokens")==40&&stat.getInt("prompt_cache_hit_tokens")==10&&!stat.has("secret"));
        try{
            check(FieldLog.append(f,sanitized)&&FieldLog.append(f,stat));
            try(BufferedReader reader=new BufferedReader(new FileReader(f))){
                check(new JSONObject(reader.readLine()).getInt("seq")==3);
                check(new JSONObject(reader.readLine()).getInt("prompt_tokens")==40&&reader.readLine()==null);
            }
            File older=new File(f.getPath()+".1");
            try{
                try(RandomAccessFile rf=new RandomAccessFile(f,"rw")){rf.setLength(2097153);}
                check(FieldLog.append(f,stat)&&older.length()==2097153&&f.length()<1024);
            }finally{older.delete();}
        }finally{f.delete();}
        System.out.println("PASS 144 zones, raw probes, missing or truncated zones, privacy allowlist, usage and JSONL append");
    }
}
