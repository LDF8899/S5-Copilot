package cn.s5.voice;
import org.json.*;
import java.io.*;
import java.util.Arrays;
import java.nio.charset.StandardCharsets;

/** Fixture-only checks on ART against the compiled APK. No Android app state or HTTP. */
public class ApiTest {
    static void check(boolean b){if(!b)throw new AssertionError();}
    static String str(byte[] a){return new String(a,StandardCharsets.UTF_8);}
    public static void main(String[] args)throws Exception{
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
