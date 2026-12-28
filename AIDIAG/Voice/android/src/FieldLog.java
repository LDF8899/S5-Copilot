package cn.s5.voice;
import android.content.*;
import android.os.*;
import org.json.*;
import java.io.*;
import java.nio.charset.StandardCharsets;

/** Local diagnostics. Whitelisted camera numbers and timings. No prompts, audio, location or network identifiers. */
final class FieldLog {
    static final String FILE="LUMI-060.jsonl";
    static final String[] STEPS={
        "P 档 · 标准格调、AWB，镜头对准静止场景",
        "A 档 · 同一画面，曝光补偿 0",
        "A 档 · 曝光补偿 +1 EV",
        "A 档 · 曝光补偿 −1 EV",
        "补偿恢复 0，切到 S 档",
        "M 档 · ISO 400，1/100 秒，F5.6 或可用光圈",
        "只改快门到 1/200 秒",
        "只改 ISO 到 800",
        "保持 M 档固定曝光 · 亮块位于画面左上",
        "同一亮块移到右上",
        "同一亮块移到右下",
        "同一亮块移到左下",
        "同一亮块移到中心",
        "遮住镜头 · 暗场",
        "恢复场景，AF-S 单区，对焦框居中",
        "对焦框移到左上",
        "对焦框移到右下",
        "框回中心，切 AF-C",
        "切 MF · 对焦近处（约 1 米）",
        "MF 对焦远处",
        "白平衡设为日光",
        "白平衡设为 5600 K",
        "恢复 AWB，照片格调切黑白",
        "切 V-Log，保持相同画面",
        "恢复标准格调，变焦至广角端",
        "变焦至长焦端",
        "视频待机 4K 24p 或 25p（不录像）",
        "视频待机 4K 60p 或 50p（不录像）",
        "回 P 档，恢复常用设置"
    };
    static final String NUM="av tv sv sav stv ssv ib uiso st foc lens vid rec scr fps out6 prog mm fm fmf af afx afy afw afh afst wm ws wba wbg focal fmin fmax maxap isox tvx aedev ev tick seq";
    final Context app;
    final File file;
    final long session=System.currentTimeMillis();
    final long begin=SystemClock.elapsedRealtime();
    long beat;
    volatile long interval;
    volatile int heartbeats,screenOff,hotspot;
    volatile boolean stopped;
    volatile int step;
    volatile int count;
    volatile boolean failed;
    volatile String last="";
    FieldLog(Context a){
        app=a;file=path(a);
        step=Math.max(0,Math.min(STEPS.length,a.getSharedPreferences("lumi_test",0).getInt("step",0)));
    }
    static long size(Context a){
        File f=path(a);return f.length()+new File(f.getPath()+".1").length();
    }
    static synchronized boolean clearFiles(Context a){
        File f=path(a),old=new File(f.getPath()+".1");
        return (!old.exists()||old.delete())&&(!f.exists()||f.delete());
    }
    static File path(Context a){
        File d=a.getExternalFilesDir(null);
        return new File(d==null?a.getFilesDir():d,FILE);
    }
    synchronized void move(int next){
        step=Math.max(0,Math.min(STEPS.length,next));
        app.getSharedPreferences("lumi_test",0).edit().putInt("step",step).apply();
    }
    String prompt(){
        int s=step;
        return (failed?"日志写入失败，检查存储\n":"")+
          (s==STEPS.length?"引导完成 · 可继续自由采样":(s+1)+"/"+STEPS.length+"  "+STEPS[s])+
          "\n本次已存 "+count+" 条  "+last;
    }
    static JSONObject clean(String raw)throws JSONException {
        JSONObject in=new JSONObject(raw),out=new JSONObject();
        for(String k:NUM.split(" ")){
            Object v=in.opt(k);
            if(v instanceof Number)out.put(k,((Number)v).longValue());
        }
        String z=in.optString("z","");
        if(!(z.isEmpty()||z.matches("[0-9a-fA-F]{576}")))throw new JSONException("zone");
        out.put("z",z);
        String probe=in.optString("probe","");
        if(probe.matches("[0-9a-fA-F]{92}"))out.put("probe",probe);
        String lens=in.optString("lensn","");
        if(lens.matches("[a-zA-Z0-9 ._+()/\\-]{1,44}"))out.put("lensn",lens);
        return out;
    }
    static JSONObject usage(JSONObject body)throws JSONException {
        JSONObject u=body.optJSONObject("usage"),safe=new JSONObject();
        for(String k:new String[]{"prompt_tokens","completion_tokens","prompt_cache_hit_tokens","prompt_cache_miss_tokens","total_tokens"}){
            Object x=u==null?null:u.opt(k);
            safe.put(k,x instanceof Number&&((Number)x).longValue()>=0?x:JSONObject.NULL);
        }
        return safe;
    }
    static synchronized boolean append(File file,JSONObject obj)throws IOException {
        if(file.length()>2097152L){
            File old=new File(file.getPath()+".1");
            if(!file.renameTo(old))return false;
        }
        try(FileOutputStream f=new FileOutputStream(file,true)){
            f.write((obj.toString()+"\n").getBytes(StandardCharsets.UTF_8));
        }
        return true;
    }
    synchronized boolean event(String kind,Object... pairs){
        if(stopped)return false;
        if("stop".equals(kind))stopped=true;
        try{
            long now=SystemClock.elapsedRealtime();
            JSONObject o=new JSONObject().put("session",session).put("ms",now-begin).put("type",kind)
                .put("screen",app.getSystemService(PowerManager.class).isInteractive());
            for(int i=0;i<pairs.length;i+=2)o.put((String)pairs[i],pairs[i+1]);
            if(append(file,o))return true;
        }catch(Exception ignored){}
        failed=true;return false;
    }
    void network(String type){
        long now=SystemClock.elapsedRealtime();
        long dt=beat==0?0:now-beat;beat=now;
        String route;
        try{route=CameraWifi.route(app);}catch(Exception ignore){route="unknown";}
        if(type.equals("ping")){
            interval=dt;heartbeats++;
            if(route.startsWith("相机热点"))hotspot++;
            if(!app.getSystemService(PowerManager.class).isInteractive())screenOff++;
        }
        event(type,"route",route,"interval_ms",dt);
    }
    synchronized void sample(String raw)throws IOException{
        try{
            JSONObject o=clean(raw);int s=step;
            if(!o.has("probe")||!o.has("seq")||!o.has("av"))throw new JSONException("incomplete");
            if(!event("sample","index",s+1,"target",s<STEPS.length?STEPS[s]:"自由","ctx",o))
                throw new IOException("写入失败");
            count++;last="上次亮度 "+(o.optString("z").length()==576?"144 区":"缺失");
            move(s+1);
        }catch(JSONException e){event("invalid_sample");throw new IOException("采样格式异常");}
    }
    void clip(String json,int id,int bytes){
        try{event("voice","clip",id,"audio_ms",bytes/96,"ctx",clean(json));}
        catch(JSONException e){event("missing_snapshot","clip",id,"audio_ms",bytes/96);}
    }
}
