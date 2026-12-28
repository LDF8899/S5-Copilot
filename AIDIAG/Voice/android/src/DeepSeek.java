package cn.s5.voice;
import android.net.*;
import android.content.Context;
import android.content.SharedPreferences;
import org.json.*;
import java.io.*;
import java.util.*;
import java.util.concurrent.*;
import java.nio.charset.StandardCharsets;
import javax.net.ssl.HttpsURLConnection;
import java.net.URL;

/** One foreground session. Only use a separately requested cellular network. */
final class DeepSeek implements Receiver.Assistant {
    final LinkService app;
    final int gen;
    final SharedPreferences prefs;
    volatile HttpsURLConnection pending;
    volatile boolean closed;
    volatile int taskId;
    final boolean onlineVoice;
    DeepSeek(LinkService a,int g,SharedPreferences p){
        app=a;gen=g;prefs=p;onlineVoice=p.getBoolean("remote",false);
    }
    boolean current(){return !closed&&gen==app.generation;}
    void stop(){
        closed=true;HttpsURLConnection c=pending;
        if(c!=null)new Thread(c::disconnect,"cancel-http").start();
    }
    static final class Problem extends Exception {
        Problem(String message){super(message);}
    }
    interface Work<T>{T run() throws Exception;}
    <T>T bounded(Work<T> job,int seconds)throws Exception {
        FutureTask<T> f=new FutureTask<>(job::run);
        new Thread(f,"DeepSeek").start();
        try{return f.get(seconds,TimeUnit.SECONDS);}
        catch(ExecutionException e){
            if(e.getCause() instanceof Problem)throw (Problem)e.getCause();
            if(e.getCause() instanceof JSONException)throw new Problem("服务响应格式异常");
            throw new Problem("请求失败，请检查移动数据");
        }catch(TimeoutException ex){
            ++taskId;
            f.cancel(true);HttpsURLConnection c=pending;
            if(c!=null)new Thread(c::disconnect).start();
            throw new Problem("请求超时，请重试");
        }
    }
    interface Online<T>{T work(Network n,String key)throws Exception;}
    <T>T cellular(Online<T> fn)throws Exception{
        String k;
        try{k=Vault.load(prefs);}catch(Exception e){throw new Problem("请在手机重新填写密钥");}
        ConnectivityManager cm=(ConnectivityManager)app.getSystemService(Context.CONNECTIVITY_SERVICE);
        ArrayBlockingQueue<Network> q=new ArrayBlockingQueue<>(1);
        ConnectivityManager.NetworkCallback cb=new ConnectivityManager.NetworkCallback(){
            public void onAvailable(Network network){q.offer(network);}
        };
        NetworkRequest req=new NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_CELLULAR)
            .addCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET).build();
        cm.requestNetwork(req,cb);
        try{
            Network n=q.poll(7,TimeUnit.SECONDS);
            if(n==null)throw new Problem("请开启手机移动数据");
            if(!current())throw new InterruptedIOException();
            return fn.work(n,k);
        } finally {try{cm.unregisterNetworkCallback(cb);}catch(Exception ignored){}}
    }
    static byte[] bytes(String s){return s.getBytes(StandardCharsets.UTF_8);}
    static byte[] read(InputStream in,int max)throws IOException {
        ByteArrayOutputStream b=new ByteArrayOutputStream();byte[] chunk=new byte[8192];int r;
        while((r=in.read(chunk))!=-1){
            if(b.size()+r>max)throw new IOException("size");
            b.write(chunk,0,r);
        }
        return b.toByteArray();
    }
    static String error(int code,String stage){
        switch(code){
            case 401:return "密钥无效，请在手机重新设置";
            case 402:return "DeepSeek 余额不足";
            case 403:return stage+"服务无权限";
            case 404:return stage+"接口或模型不可用";
            case 429:return "请求过于频繁，稍后再试";
            case 400:case 422:return stage+"请求被拒绝，请检查服务支持";
            default:return stage+"失败 HTTP "+code;
        }
    }
    byte[] post(Network n,String k,String path,String mime,byte[] data,String stage,int attempt)throws Exception {
        if(!current()||Thread.interrupted()||taskId!=attempt)throw new InterruptedIOException();
        HttpsURLConnection c=(HttpsURLConnection)n.openConnection(new URL("https://api.deepseek.com"+path));
        pending=c;
        try{
            c.setInstanceFollowRedirects(false);c.setUseCaches(false);
            c.setConnectTimeout(7500);c.setReadTimeout(25000);
            c.setRequestMethod("POST");c.setDoOutput(true);
            c.setRequestProperty("Content-Type",mime);
            c.setRequestProperty("Authorization","Bearer "+k);
            c.setFixedLengthStreamingMode(data.length);
            try(OutputStream out=c.getOutputStream()){
                if(!current()||taskId!=attempt)throw new InterruptedIOException();
                out.write(data);
            }
            int rc=c.getResponseCode();
            if(rc!=200)throw new Problem(error(rc,stage));
            if(path.endsWith("/tts") && (c.getContentType()==null ||
              !(c.getContentType().startsWith("audio/")||c.getContentType().startsWith("application/octet-stream"))))
                throw new Problem("语音格式异常");
            try(InputStream in=c.getInputStream()){return read(in,2097152);}
        }finally{c.disconnect();if(pending==c)pending=null;}
    }
    static byte[] form(File wav,String boundary)throws IOException{
        ByteArrayOutputStream b=new ByteArrayOutputStream();
        b.write(bytes("--"+boundary+"\r\nContent-Disposition: form-data; name=\"file\"; filename=\"voice.wav\"\r\nContent-Type: audio/wav\r\n\r\n"));
        try(InputStream in=new FileInputStream(wav)){b.write(read(in,1152044));}
        b.write(bytes("\r\n--"+boundary+"--\r\n"));return b.toByteArray();
    }
    static JSONObject msg(String role,String s)throws JSONException{
        return new JSONObject().put("role",role).put("content",s);
    }
    static boolean needsWeb(String q){return q.matches("(?s).*(天气|下雨|气温|降水|风速|预报|日落|日出|蓝调时刻|日出时间|晚霞|云量|实时|联网|搜索|今天会|明天会).*");}
    static byte[] chat(String q)throws JSONException{
        String prompt="你是一代松下 DC-S5 摄影助手。中文纯文本，直接回答，尽量在60字内，最多85字，不要Markdown、表情或引文标号。先给可执行建议，曝光参数标明快门、光圈、ISO。你只收到语音转写，没有画面、相机参数和定位，不要假装看到画面。实时天气须查可靠来源并说明地点和时间，地点不明先询问城市，不得编造。手机当地时间为"+
            new java.text.SimpleDateFormat("yyyy-MM-dd HH:mm Z",Locale.US).format(new Date());
        JSONObject o=new JSONObject().put("model","deepseek-flash").put("stream",false)
            .put("thinking",new JSONObject().put("type","disabled")).put("max_tokens",350)
            .put("messages",new JSONArray().put(msg("system",prompt)).put(msg("user",q)));
        if(needsWeb(q))o.put("tools",new JSONArray().put(new JSONObject().put("type","deepseek_web_search")));
        return bytes(o.toString());
    }
    static String parse(byte[] data,boolean asr)throws Exception{
        JSONObject json=new JSONObject(new String(data,StandardCharsets.UTF_8));
        if(!json.isNull("error"))throw new Problem("DeepSeek 服务异常，请重试");
        Object v=asr?json.opt("text"):json.getJSONArray("choices").getJSONObject(0).getJSONObject("message").opt("content");
        if(!(v instanceof String)||((String)v).trim().isEmpty())
            throw new Problem(asr?"没有听清，请再说一次":"未获得有效回答");
        return ((String)v).trim();
    }
    public Receiver.Reply ask(File wav)throws IOException{
        if(!current())throw new InterruptedIOException();
        final int attempt=++taskId;
        try{
            app.update(gen,"正在识别语音…","","");
            String a=bounded(()->cellular((n,k)->{
                String boundary="S5-"+UUID.randomUUID();
                String q=parse(post(n,k,"/v1/tools/asr","multipart/form-data; boundary="+boundary,
                                    form(wav,boundary),"语音识别",attempt),true);
                if(current()&&attempt==taskId)app.update(gen,needsWeb(q)?"正在查询…":"正在回答…",q,"");
                String result=parse(post(n,k,"/chat/completions","application/json",chat(q),"问答",attempt),false);
                return result.replace(k,"[已隐藏]");
            }),55);
            if(!current())throw new InterruptedIOException();
            app.update(gen,"回答已生成",null,a);
            return new Receiver.Reply(false,a);
        }catch(Exception ex){
            if(!current())throw new InterruptedIOException();
            String msg=ex instanceof Problem?ex.getMessage():"网络请求失败";
            app.update(gen,"暂未获得回答",null,msg);
            return new Receiver.Reply(true,msg);
        }
    }
    public void delivered(Receiver.Reply r){
        app.update(gen,r.error?"提示已传回相机":"回答已传回相机",null,null);
    }
    public byte[] speech(String text)throws IOException{
        if(!current())throw new InterruptedIOException();
        final int attempt=++taskId;
        try{
            app.update(gen,"正在准备机身朗读…",null,null);
            byte[] pcm=bounded(()->{
                if(!onlineVoice)return app.offlineSpeech(gen,text);
                return cellular((n,k)->{
                    byte[] req=bytes(new JSONObject().put("text",text).put("voice_id","stella").put("format","pcm").toString());
                    byte[] raw=post(n,k,"/v1/tools/tts","application/json",req,"语音合成",attempt);
                    return SpeechAudio.convert(raw,24000,1,0,raw.length);
                });
            },24);
            if(pcm.length<128)throw new IOException();
            app.update(gen,"语音已生成，传回相机",null,null);
            return pcm;
        }catch(Exception ex){
            if(!current())throw new InterruptedIOException();
            app.update(gen,onlineVoice?"合成失败，已保留文字":"离线中文语音不可用，可切换云端朗读",null,null);
            return new byte[0];
        }
    }
}
