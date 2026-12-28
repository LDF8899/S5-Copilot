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
    static String styleName(int s){
        switch(s){
            case 0:return "Standard"; case 1:return "Vivid"; case 2:return "Natural";
            case 3:return "Monochrome"; case 4:return "L.Monochrome"; case 5:return "Scenery";
            case 6:return "Portrait"; case 9:return "Like709"; case 10:return "V-Log";
            case 11:return "V-Log L"; case 12:return "Like2100(HLG)"; case 13:return "L.Monochrome D";
            case 14:return "Flat"; case 15:return "Cinelike D2"; case 16:return "Cinelike V2";
            case 17:return "HLG Photo(Std)"; case 23:return "HLG Photo(Mono)";
            case 28:return "L.ClassicNeo"; case 29:return "L.Monochrome S";
            case 30:case 31:case 32:case 33:case 34:case 35:case 36:case 37:case 38:case 39:
                return "My Photo Style "+(s-29);
            default:return "Other("+s+")";
        }
    }
    static String shutterText(double tv){
        double t=Math.pow(2.0,-tv/256.0);
        if(!(t>0)||Double.isInfinite(t)||Double.isNaN(t))return "?";
        if(t<1.0)return "1/"+Math.round(1.0/t)+"s";
        if(t>=10.0)return String.format(Locale.US,"%.1fs",t);
        return String.format(Locale.US,"%.2fs",t);
    }
    static final double[] APERTURE_STEPS={1.0,1.1,1.2,1.4,1.6,1.8,2.0,2.2,2.5,2.8,3.2,3.5,4.0,4.5,5.0,5.6,6.3,7.1,8.0,9.0,10.0,11.0,13.0,14.0,16.0,18.0,20.0,22.0};
    static String apertureText(double av){
        double n=Math.pow(2.0,av/512.0);
        double best=APERTURE_STEPS[0],bd=1e9;
        for(double s:APERTURE_STEPS){double d=Math.abs(Math.log(s/n));if(d<bd){bd=d;best=s;}}
        if(bd<0.09)return best==Math.rint(best)?String.format(Locale.US,"F%.0f",best):String.format(Locale.US,"F%.1f",best);
        return String.format(Locale.US,"F%.1f",n);
    }
    static final int[] ISO_STEPS={50,64,80,100,125,160,200,250,320,400,500,640,800,1000,1250,1600,2000,2500,3200,4000,5000,6400,8000,10000,12800,16000,20000,25600,32000,40000,51200,102400,204800};
    static String isoText(double sv,double ib){
        double iso=100.0*Math.pow(2.0,(sv-ib)/256.0);
        if(!(iso>0)||Double.isInfinite(iso))return "ISO ?";
        int best=ISO_STEPS[0]; double bd=1e9;
        for(int s:ISO_STEPS){double d=Math.abs(Math.log(s/iso));if(d<bd){bd=d;best=s;}}
        return bd<0.09?("ISO "+best):(String.format(Locale.US,"ISO %.0f",iso));
    }
    static String progText(int p){
        switch(p){
            case 0x10:return "A(光圈优先)"; case 0x11:return "S(快门优先)";
            case 0x12:return "M(手动)"; default:return "P/iA(自动)";
        }
    }
    static String meteringText(int m){
        switch(m){
            case 0:return "点测光"; case 1:return "中央加权测光";
            case 2:return "多重测光"; case 3:return "高光加权测光";
            default:return "其他("+m+")";
        }
    }
    static String focusModeText(int m,int flag){
        int v=m==4?(flag!=0?6:1):m==5?(flag!=0?7:5):m==6?8:2;
        switch(v){
            case 1:return "AF自动"; case 2:return "MF(手动)";
            case 5:return "AF连续"; case 6:return "AF-S(单次)";
            case 7:return "AF-C(连续)"; case 8:return "AF-F(视频连续)";
            default:return "AF("+v+")";
        }
    }
    static String afAreaText(int a){
        switch(a){
            case 0:return "人物/动物识别"; case 1:return "追踪";
            case 2:return "225区"; case 3:return "区域";
            case 4:return "单区"; case 5:return "精确点";
            default:return "其他("+a+")";
        }
    }
    static String wbText(int wm,int ws){
        String base=wm==12?"AWB(自动)":wm==13?"手动/自定义":("模式"+wm);
        return ws!=0?base+"(子模式"+ws+")":base;
    }
    static String shutterCodeText(long raw){
        if(raw==0)return "?";
        long mag=raw&0x3FFFFFFFL;
        if(mag==0)return "?";
        double sec=(raw&0x80000000L)!=0?mag/10.0:10.0/mag;
        if(sec<1.0)return "1/"+Math.round(1.0/sec)+"s";
        return String.format(Locale.US,"%.1fs",sec);
    }
    static String signedEv(int q8){
        double ev=q8/256.0;
        return String.format(Locale.US,"%+.2fEV",ev);
    }
    static String describe(String raw){
        try{
            JSONObject o=new JSONObject(raw);
            int st=o.optInt("st",-1),vid=o.optInt("vid",0),rec=o.optInt("rec",0);
            int uiso=o.optInt("uiso",0),lens=o.optInt("lens",0),fps=o.optInt("fps",0);
            long foc=o.optLong("foc",0);
            int scr=o.optInt("scr",0),out6=o.optInt("out6",0),ib=o.optInt("ib",0);
            int av=o.optInt("av",0),tv=o.optInt("tv",0),sv=o.optInt("sv",0);
            int sav=o.optInt("sav",0),stv=o.optInt("stv",0),ssv=o.optInt("ssv",0);
            int prog=o.optInt("prog",-1),meter=o.optInt("mm",-1);
            int fm=o.optInt("fm",-1),fmf=o.optInt("fmf",0),af=o.optInt("af",-1);
            int afx=o.optInt("afx",0),afy=o.optInt("afy",0),afw=o.optInt("afw",0),afh=o.optInt("afh",0),afst=o.optInt("afst",0);
            int wm=o.optInt("wm",-1),ws=o.optInt("ws",0);
            int wba=o.optInt("wba",0),wbg=o.optInt("wbg",0);
            int focal=o.optInt("focal",0),fmin=o.optInt("fmin",0),fmax=o.optInt("fmax",0);
            int maxap=o.optInt("maxap",0),isox=o.optInt("isox",0);long tvx=o.optLong("tvx",0);
            int aedev=o.optInt("aedev",0),ev=o.optInt("ev",0);
            String lensn=o.optString("lensn","");
            StringBuilder b=new StringBuilder("相机实时数据（提问时读取）：\n");
            b.append("- 模式：").append((vid&4)!=0?"视频/创意视频":"拍照")
             .append("；录像=").append(rec==1?"是":"否")
             .append("；取景=").append(scr==0x1001?"LiveView":("0x"+Integer.toHexString(scr)))
             .append("；帧率=").append(fps)
             .append("；照片格调=").append(styleName(st))
             .append("；ISO设置=").append(uiso==0?"自动":"手动");
            if(prog>=0)b.append("；程序模式=").append(progText(prog)).append("(raw ").append(prog).append(")");
            if(o.has("ev"))b.append("；曝光补偿计算值=").append(signedEv(ev)).append("(Q8=").append(ev).append(")");
            if(meter>=0)b.append("；测光=").append(meteringText(meter));
            b.append("\n");
            if(focal>0||focal==0&&fmax>0||!lensn.isEmpty()){
                b.append("- 镜头：");
                if(lensn.isEmpty())b.append(lens!=0?"已安装":"未检测");
                else b.append(lensn);
                if(focal>0){
                    b.append("；焦距=").append(focal).append("mm");
                    if(fmax>0)b.append("（变焦范围").append(fmin>0?fmin:"?").append("-").append(fmax).append("mm）");
                }
                if(maxap>0)b.append("；最大光圈=").append(apertureText(maxap)).append("(Av=").append(maxap).append(")");
                b.append("\n");
            }
            if(fm>=0||af>=0||lens!=0&&foc>=50){
                b.append("- 对焦：");
                if(fm>=0)b.append(focusModeText(fm,fmf)).append("(raw ").append(fm).append("/flag ").append(fmf).append(")");
                if(af>=0){if(fm>=0)b.append("；");b.append("对焦区域=").append(afAreaText(af)).append("(raw ").append(af).append(")");}
                if(afw>0||afh>0){
                    if(fm>=0||af>=0)b.append("；");
                    int xp=Math.round(afx*100f/256f),yp=Math.round(afy*100f/256f);
                    int wp=Math.round(afw*100f/256f),hp=Math.round(afh*100f/256f);
                    b.append("对焦框=").append(xp).append(",").append(yp).append("%_")
                     .append(wp).append("x").append(hp).append("%(中心")
                     .append(Math.round((afx+afw/2f)*100f/256f)).append(",")
                     .append(Math.round((afy+afh/2f)*100f/256f)).append("%)");
                }
                if(afst!=0){
                    if(fm>=0||af>=0||afw>0||afh>0)b.append("；");
                    b.append("AF状态=0x").append(Integer.toHexString(afst));
                    if((afst&0x80)!=0)b.append("[AF完成]");
                    if((afst&0x02)!=0)b.append("[合焦]");
                }
                if(lens!=0&&foc>=50){
                    if(fm>=0||af>=0)b.append("；");
                    b.append("距离=");
                    if(foc>=100000L||foc==0x7FFFFFFFL)b.append("远/无穷远");
                    else b.append(String.format(Locale.US,"%.2fm",foc/1000.0));
                }
                b.append("\n");
            }
            if(wm>=0){
                b.append("- 白平衡：").append(wbText(wm,ws));
                if(wba!=0||wbg!=0)b.append("；偏移 A-B=").append(wba>0?"+":"").append(wba)
                 .append(", G-M=").append(wbg>0?"+":"").append(wbg);
                b.append("\n");
            }
            b.append("- 实测曝光：").append(shutterText(tv)).append(" ").append(apertureText(av)).append(" ").append(isoText(sv,ib))
             .append("（APEX av=").append(av).append(" tv=").append(tv).append(" sv=").append(sv).append(" 基准=").append(ib).append("）\n");
            if(isox>0||tvx!=0||aedev!=0){
                b.append("- 实时读数：");
                if(isox>0)b.append("直接ISO=").append(isox);
                if(tvx!=0){if(isox>0)b.append("；");b.append("快门编码→").append(shutterCodeText(tvx)).append("(raw ").append(tvx).append(")");}
                if(aedev!=0){if(isox>0||tvx!=0)b.append("；");b.append("AE偏差(目标-实测)=").append(signedEv(aedev));}
                b.append("\n");
            }
            b.append("- AE目标：").append(shutterText(stv)).append(" ").append(apertureText(sav)).append(" ").append(isoText(ssv,ib)).append("\n");
            if(out6!=0)b.append("- 慢快门取景标志 out6=").append(out6).append("\n");
            String z=o.optString("z","");
            if(z.length()>=144*4){
                int[] pct=new int[144];int sum=0,hi=0,lo=0;
                for(int i=0;i<144;i++){
                    int v=0;
                    try{v=Integer.parseInt(z.substring(i*4,i*4+4),16);}catch(NumberFormatException ignored){}
                    int p=Math.min(100,(int)Math.round(v*100.0/65535.0));
                    pct[i]=p;sum+=p;if(p>=80)hi++;if(p<=8)lo++;
                }
                b.append("- 场景12×12分区亮度(0全黑..100饱和；数组行优先，方向未校准)：平均").append(Math.round(sum/144.0))
                 .append("，亮区(>=80)").append(hi).append("/144，暗区(<=8)").append(lo).append("/144\n");
                for(int r=0;r<12;r++){
                    b.append("  ");
                    for(int c=0;c<12;c++){
                        if(c>0)b.append(' ');
                        int p=pct[r*12+c];
                        if(p<10)b.append('0');
                        b.append(p);
                    }
                    b.append('\n');
                }
            }else b.append("- 场景亮度：无144区数据\n");
            return b.toString();
        }catch(Exception ex){
            return "相机原始数据："+raw+"\n";
        }
    }
    static byte[] chat(String q,String context)throws JSONException{
        String data=context==null||context.isEmpty()?"":describe(context);
        boolean has=!data.isEmpty();
        String prompt="你是一代松下 DC-S5 摄影助手。中文纯文本，直接回答，尽量在60字内，最多85字，不要Markdown、表情或引文标号。先给可执行建议，曝光参数标明快门、光圈、ISO。"
            +(has
                ?"用户消息末尾附有机身实测参数（含程序模式、测光、对焦模式/区域/距离、镜头与焦距、白平衡及偏移、实时ISO/快门、AE偏差、曝光补偿）和12×12分区亮度；请据此判断曝光并给出具体调整值（例如快门/光圈/ISO改到多少、曝光补偿±EV，必要时建议测光/对焦/白平衡调整）。分区亮度只代表明暗分布且方向未校准，不代表看到了画面，不要编造构图或色彩细节。"
                :"你只收到语音转写，没有画面、相机参数和定位，不要假装看到画面；缺少数据时可先给通用建议并说明。")
            +"实时天气须查可靠来源并说明地点和时间，地点不明先询问城市，不得编造。手机当地时间为"+
            new java.text.SimpleDateFormat("yyyy-MM-dd HH:mm Z",Locale.US).format(new Date());
        String user=has?q+"\n\n"+data:q;
        JSONObject o=new JSONObject().put("model","deepseek-flash").put("stream",false)
            .put("thinking",new JSONObject().put("type","disabled")).put("max_tokens",350)
            .put("messages",new JSONArray().put(msg("system",prompt)).put(msg("user",user)));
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
    public Receiver.Reply ask(File wav,String context)throws IOException{
        if(!current())throw new InterruptedIOException();
        final int attempt=++taskId;
        try{
            app.update(gen,"正在识别语音…","","");
            String a=bounded(()->cellular((n,k)->{
                String boundary="S5-"+UUID.randomUUID();
                String q=parse(post(n,k,"/v1/tools/asr","multipart/form-data; boundary="+boundary,
                                    form(wav,boundary),"语音识别",attempt),true);
                if(current()&&attempt==taskId)app.update(gen,needsWeb(q)?"正在查询…":"正在回答…",q,"");
                String result=parse(post(n,k,"/chat/completions","application/json",chat(q,context),"问答",attempt),false);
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
