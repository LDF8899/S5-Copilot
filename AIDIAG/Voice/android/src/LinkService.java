package cn.s5.voice;

import android.app.*;
import android.content.*;
import android.net.*;
import android.net.wifi.WifiManager;
import android.os.*;
import android.speech.tts.*;
import java.io.*;
import java.net.*;
import java.security.SecureRandom;
import java.util.Locale;
import java.util.concurrent.*;

/** Own the transport, AI calls and audio independently of Activity visibility.
 * Only an explicit user action starts a session. Never auto-pair after a kill. */
public final class LinkService extends Service {
    static final String STOP="cn.s5.voice.DISCONNECT";
    static final String CHANNEL="camera";
    final Handler main=new Handler(Looper.getMainLooper());
    final class Local extends Binder {LinkService owner(){return LinkService.this;}}
    final Local binder=new Local();
    public IBinder onBind(Intent i){return binder;}
    Runnable observer;
    volatile Socket socket;
    volatile int generation;
    boolean online;
    LinkPhase phase=LinkPhase.IDLE;
    String recovery="";
    int clips;
    String status="等待连接",pin="",assistant="",question="",answer="";
    SharedPreferences prefs;
    DeepSeek ai;
    File last;
    PowerManager.WakeLock cpu;
    WifiManager.WifiLock radio;
    CameraWifi camera;
    volatile FieldLog diagnostic;
    final Preview.Slot preview=new Preview.Slot();
    final java.util.ArrayList<Meter> readings=new java.util.ArrayList<>();
    int readingCount;
    void reading(int g,org.json.JSONObject data,String source){
        Meter value=new Meter(data,source);
        main.post(()->{
            if(g!=generation)return;
            readings.add(0,value);readingCount++;
            if(readings.size()>24)readings.remove(24);
            changed();
        });
    }
    public void onCreate(){
        super.onCreate();
        last=new File(getFilesDir(),"last.wav");
        prefs=getSharedPreferences("assistant",MODE_PRIVATE);
        if(Build.VERSION.SDK_INT>=26){
            NotificationChannel channel=new NotificationChannel(CHANNEL,"相机连接",NotificationManager.IMPORTANCE_LOW);
            channel.setShowBadge(false);
            getSystemService(NotificationManager.class).createNotificationChannel(channel);
        }
    }
    void changed(){if(observer!=null)observer.run();}
    void update(int gen,String state,String q,String a){
        main.post(()->{
            if(gen!=generation)return;
            assistant=state;if(q!=null)question=q;if(a!=null)answer=a;changed();
        });
    }
    Notification notification(){
        int flags=PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT;
        PendingIntent open=PendingIntent.getActivity(this,0,new Intent(this,Main.class)
            .addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP|Intent.FLAG_ACTIVITY_SINGLE_TOP),flags);
        PendingIntent stop=PendingIntent.getService(this,1,new Intent(this,LinkService.class).setAction(STOP),flags);
        Notification.Builder n=Build.VERSION.SDK_INT>=26?new Notification.Builder(this,CHANNEL):new Notification.Builder(this);
        return n.setSmallIcon(getApplicationInfo().icon!=0?getResources().getIdentifier("ic_notify","drawable",getPackageName()):android.R.drawable.ic_menu_camera).setContentTitle("噜咪 · DC-S5")
            .setContentText("后台连接中，点此返回应用").setContentIntent(open)
            .setOngoing(true).setOnlyAlertOnce(true).setShowWhen(false)
            .addAction(android.R.drawable.ic_menu_close_clear_cancel,"断开",stop).build();
    }
    public int onStartCommand(Intent intent,int flags,int id){
        if(intent==null||STOP.equals(intent.getAction())){
            end("已断开");return START_NOT_STICKY;
        }
        if(online)return START_NOT_STICKY;
        try{
            startForeground(53,notification());
            // The camera expects PONG within 8 s even with the display off.
            cpu=getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK,"S5Voice:link");
            cpu.acquire();
            WifiManager manager=(WifiManager)getApplicationContext().getSystemService(WIFI_SERVICE);
            radio=manager.createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF,"S5Voice:wifi");
            radio.acquire();
            boolean test=intent.getBooleanExtra("test",false);
            diagnostic=intent.getBooleanExtra("log",false)?new FieldLog(this):null;
            startLink(test);
        }catch(RuntimeException e){
            android.util.Log.w("S5Link","start "+e.getClass().getSimpleName());
            end("后台服务启动失败");
        }
        return START_NOT_STICKY;
    }
    synchronized void end(String reason){
        end(reason,"");
    }
    synchronized void end(String reason,String advice){
        phase=LinkPhase.IDLE;recovery=advice;
        ++generation;online=false;Socket s=socket;socket=null;
        FieldLog closing=diagnostic;diagnostic=null;preview.replace(null);
        if(closing!=null)closing.event("stop");
        if(ai!=null){ai.stop();ai=null;}
        if(s!=null)try{s.close();}catch(IOException ignored){}
        if(camera!=null){camera.close();camera=null;}
        if(radio!=null&&radio.isHeld())radio.release();
        if(cpu!=null&&cpu.isHeld())cpu.release();
        radio=null;cpu=null;
        status=reason;pin="";assistant="";
        stopForeground(true);stopSelf();changed();
    }
    public void onDestroy(){
        observer=null;
        if(online||cpu!=null||radio!=null)end("已断开");
        super.onDestroy();
    }
    void startLink(boolean test){
        final int g=++generation;online=true;
        phase=LinkPhase.WIFI;recovery="";
        boolean enabled=prefs.contains("key")&&prefs.getBoolean("enabled",false);
        ai=!test&&enabled?new DeepSeek(this,g,prefs):null;
        final Receiver.Assistant session=test?localDemo(g):enabled?ai:localMeter(g);
        readings.clear();readingCount=0;
        question=answer=pin="";
        assistant=test?"仅本地测试，离线合成不可用时回传刚录的前 2 秒。":"";
        final String code=String.format(Locale.US,"%06d",new SecureRandom().nextInt(1000000));
        final CameraWifi ap=new CameraWifi(this);
        camera=ap;
        final boolean direct=ap.prefs.getBoolean("direct",false);
        final FieldLog diag=diagnostic;
        status=direct?"请在系统弹窗中连接相机…":"正在连接…";changed();
        new Thread(()->{
            final LinkPhase[] progress={LinkPhase.WIFI};
            try(Socket s=new Socket()){
                if(diag!=null)diag.event("start","build","lumi-0.7.6","direct",direct,"cloud",session instanceof DeepSeek);
                Network w=direct?ap.open():wifi();
                synchronized(this){if(g!=generation)return;socket=s;}
                progress[0]=LinkPhase.SOCKET;
                main.post(()->{if(g==generation){phase=LinkPhase.SOCKET;status="正在联系相机";changed();}});
                w.bindSocket(s);
                s.connect(new InetSocketAddress("192.168.54.1",53515),5000);
                if(g!=generation)return;
                Receiver.receive(s,getFilesDir(),code,new Receiver.Events(){
                    public void picture(byte[] y)throws IOException{
                        if(g!=generation)throw new InterruptedIOException();
                        Preview image=new Preview(y);
                        main.post(()->{
                            if(g!=generation)return;
                            preview.replace(image);
                            status="收到单张预览";
                            changed();
                        });
                    }
                    public void meter(String json)throws IOException{
                        if(g!=generation)throw new InterruptedIOException();
                        try{
                            org.json.JSONObject o=FieldLog.clean(json);
                            if(!o.has("seq")||!o.has("probe")||!o.has("av"))throw new org.json.JSONException("incomplete");
                            if(diag!=null)diag.event("auto","ctx",o);
                            reading(g,o,"自动");
                        }catch(org.json.JSONException e){
                            if(diag!=null)diag.event("invalid_sample");
                        }
                    }
                    public void snapshot(String json,int id,int bytes){
                        if(g!=generation)return;
                        if(diag!=null)diag.clip(json,id,bytes);
                        if(!json.isEmpty())try{reading(g,FieldLog.clean(json),"语音");}catch(Exception ignored){}
                    }
                    public void event(String name,int size){
                        if(g!=generation)return;
                        if(name.equals("check"))progress[0]=LinkPhase.CHECK;
                        if(name.equals("ready"))progress[0]=LinkPhase.READY;
                        if(diag!=null){
                            if(name.equals("ping")||name.equals("ready"))diag.network(name);
                            else diag.event("voice".equals(name)?"transfer":name,"bytes",size);
                        }
                        if(name.equals("ping")||name.equals("reply")||name.equals("speech")||name.equals("complete"))return;
                        main.post(()->{
                        if(g!=generation)return;
                        if(name.equals("check"))phase=LinkPhase.CHECK;
                        if(name.equals("ready"))phase=LinkPhase.READY;
                        pin=name.equals("check")?code:"";
                        status=name.equals("check")?"核对配对码":name.equals("ready")?"已连接":"正在接收…";
                        changed();
                    });}
                    public void saved(File f,int id,int bytes){main.post(()->{
                        if(g!=generation)return;
                        status="已收到录音";clips++;changed();
                    });}
                },session,!test,!test&&diag!=null);
            }catch(Exception e){
                LinkPhase failed=progress[0];
                if(diag!=null&&g==generation)diag.event("disconnect","cause",e.getClass().getSimpleName(),"phase",failed.name());
                main.post(()->{if(g==generation){
                    android.util.Log.i("S5Link","closed "+failed+" "+e.getClass().getSimpleName());
                    end(failed.failure(e),failed.recovery()+(diag!=null&&diag.failed?" 日志写入失败，请检查存储。":""));
                }});
            }
        },"S5Receiver").start();
    }
    Network wifi() throws IOException {
        ConnectivityManager cm=(ConnectivityManager)getSystemService(CONNECTIVITY_SERVICE);
        for(Network n:cm.getAllNetworks()){
            NetworkCapabilities c=cm.getNetworkCapabilities(n);
            if(c==null||!c.hasTransport(NetworkCapabilities.TRANSPORT_WIFI))continue;
            LinkProperties l=cm.getLinkProperties(n);if(l==null)continue;
            for(LinkAddress a:l.getLinkAddresses())
                if(a.getAddress().getHostAddress().startsWith("192.168.54."))return n;
        }
        throw new IOException("请连接相机独立热点，保留无互联网连接");
    }
    Receiver.Assistant localMeter(int gen){
        return new Receiver.Assistant(){
            public Receiver.Reply ask(File f,String context){
                String s="收到录音，缺少测光数据。请在拍摄取景时再试。";
                try{
                    Meter m=new Meter(FieldLog.clean(context),"语音");
                    if(m.valid)s=m.compact()+"。"+m.advice;
                }catch(Exception ignored){}
                update(gen,"本地测光 · 未转写语音","",s);
                return new Receiver.Reply(false,s);
            }
            public void delivered(Receiver.Reply r){update(gen,"测光建议已传回相机",null,null);}
            public byte[] speech(String text)throws IOException{
                try{return offlineSpeech(gen,text);}
                catch(Exception ex){
                    if(gen!=generation)throw new InterruptedIOException();
                    update(gen,"离线朗读不可用，已保留文字",null,null);return new byte[0];
                }
            }
        };
    }
    Receiver.Assistant localDemo(int gen){
        return new Receiver.Assistant(){
            public Receiver.Reply ask(File f,String context){
                String s=context==null||context.isEmpty()?"本地测试，语音已收到。":"本地测试，语音和相机数据已收到。";
                update(gen,"仅本地测试","",s);
                return new Receiver.Reply(false,s);
            }
            public void delivered(Receiver.Reply r){
                update(gen,"测试文字已传回，请检查机身朗读开关",null,null);
            }
            public byte[] speech(String text)throws IOException{
                update(gen,"正在测试系统离线朗读…",null,null);
                try{
                    byte[] pcm=offlineSpeech(gen,text);
                    if(pcm.length<128)throw new IOException();
                    update(gen,"离线合成成功，正在回传",null,null);
                    return pcm;
                }catch(Exception ex){
                    if(gen!=generation)throw new InterruptedIOException();
                    update(gen,"离线合成不可用，改为回传本次录音前 2 秒",null,null);
                    try(InputStream in=new FileInputStream(last)){
                        byte[] wav=DeepSeek.read(in,1152044);
                        return SpeechAudio.convert(wav,48000,1,44,Math.min(192000,wav.length-44));
                    }
                }
            }
        };
    }
    byte[] offlineSpeech(int gen,String text)throws Exception{
        if(gen!=generation)throw new InterruptedIOException();
        String engine=null;
        for(android.content.pm.ResolveInfo r:getPackageManager().queryIntentServices(new Intent(TextToSpeech.Engine.INTENT_ACTION_TTS_SERVICE),0)){
            if((r.serviceInfo.applicationInfo.flags&android.content.pm.ApplicationInfo.FLAG_SYSTEM)==0)continue;
            engine=r.serviceInfo.packageName;
            if("com.oplus.ttsaccessibilityengine".equals(engine))break;
        }
        if(engine==null)throw new IOException();
        ArrayBlockingQueue<Integer> init=new ArrayBlockingQueue<>(1),done=new ArrayBlockingQueue<>(1);
        TextToSpeech tts=new TextToSpeech(this,s->init.offer(s),engine);
        File f=null;
        try{
            if(!Integer.valueOf(TextToSpeech.SUCCESS).equals(init.poll(6,TimeUnit.SECONDS)))throw new IOException();
            Voice selected=null;
            for(Voice v:tts.getVoices()){
                if(!"zh".equals(v.getLocale().getLanguage())||v.isNetworkConnectionRequired()||
                    v.getFeatures().contains(TextToSpeech.Engine.KEY_FEATURE_NOT_INSTALLED))continue;
                selected=v;if("CN".equals(v.getLocale().getCountry()))break;
            }
            if(selected==null||tts.setVoice(selected)!=TextToSpeech.SUCCESS||gen!=generation)throw new IOException();
            tts.setOnUtteranceProgressListener(new UtteranceProgressListener(){
                public void onStart(String id){}
                public void onDone(String id){done.offer(1);}
                public void onError(String id){done.offer(0);}
            });
            f=File.createTempFile("speech-",".wav",getCacheDir());
            if(tts.synthesizeToFile(text,new Bundle(),f,"s5")!=TextToSpeech.SUCCESS||
                    !Integer.valueOf(1).equals(done.poll(14,TimeUnit.SECONDS))||gen!=generation)throw new IOException();
            try(InputStream in=new FileInputStream(f)){return SpeechAudio.wave(DeepSeek.read(in,8388608));}
        }finally{tts.shutdown();if(f!=null)f.delete();}
    }
}
