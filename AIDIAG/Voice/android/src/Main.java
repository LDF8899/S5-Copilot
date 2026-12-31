package cn.s5.voice;
import android.app.Activity;
import android.app.AlertDialog;
import android.text.InputType;
import android.os.Bundle;
import android.os.Build;
import android.Manifest;
import android.graphics.*;
import android.graphics.drawable.GradientDrawable;
import android.media.MediaPlayer;
import android.view.*;
import android.widget.*;
import android.content.*;
import java.io.*;
import java.util.Locale;

public final class Main extends Activity {
    static final int WHITE=0xfff7f8f8, MUTED=0xffa4abb7, BLUE=0xff9ca6ff;
    TextView status, hint, clipText, codeText;
    Button connect, play, save;
    Wave wave;
    File last;
    MediaPlayer player;
    boolean online;
    SharedPreferences prefs;
    TextView aiState,question,answer;
    Button settings,demo;
    Button network;
    ImageView photo;
    TextView photoHint;
    Button attach,discard;
    Button choose;
    LinkService pickerOwner;
    int pickerGeneration;
    long pickerToken;
    boolean loadingPhoto;
    final Runnable photoTick=this::paintPhoto;
    Button reviewOnce;
    CheckBox logSession;
    TextView route;
    SharedPreferences ap;
    boolean pendingTest,pendingStart;
    final Runnable refreshRoute=new Runnable(){
        public void run(){
            refreshTools();paintPhoto();
            route.postDelayed(this,3000);
        }
    };
    int px(int n) {return (int)(n*getResources().getDisplayMetrics().density+0.5f);}
    GradientDrawable bg(int c,int radius) {
        GradientDrawable g=new GradientDrawable();g.setColor(c);g.setCornerRadius(px(radius));return g;
    }
    LinearLayout box(LinearLayout parent) {
        LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.VERTICAL);
        l.setPadding(px(18),px(17),px(18),px(18));
        GradientDrawable g=bg(SURFACE,20);g.setStroke(px(1),0xff27292f);l.setBackground(g);
        add(parent,l,-2,16);return l;
    }
    void add(LinearLayout root,View v,int height,int top) {
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,height<0?height:px(height));
        lp.topMargin=px(top);root.addView(v,lp);
    }
    TextView label(LinearLayout p,String s,int size,int color,int top) {
        TextView v=new TextView(this);v.setTextColor(color);v.setTextSize(size);v.setText(s);
        v.setLineSpacing(px(2),1);add(p,v,-2,top);return v;
    }
    Button button(LinearLayout p,String s,int c,View.OnClickListener ev) {
        Button b=new Button(this);b.setText(s);b.setTextColor(WHITE);b.setBackground(new android.graphics.drawable.RippleDrawable(android.content.res.ColorStateList.valueOf(0x28ffffff),bg(c,13),null));
        b.setOnClickListener(ev);b.setTextSize(16);b.setAllCaps(false);add(p,b,50,12);return b;
    }
    static final int INK=0xff090a0e, SURFACE=0xff14151b, SOFT=0xff242631, PRIMARY=0xff5e6ad2;
    final ScrollView[] pages=new ScrollView[3];
    final LinearLayout[] tabs=new LinearLayout[3];
    final TextView[] captions=new TextView[3], readings=new TextView[4];
    final NavGlyph[] glyphs=new NavGlyph[3];
    TextView title,badge,device,scene,summary,notes,meterTime,details,counters,diagnosis,routeHint,storage;
    Button history,example,notification;
    LinearLayout recent;
    Heat heat,mini;
    Meter pinned,latest;
    int page;
    SharedPreferences uiPrefs;
    String sessionKey="";
    void tab(int i){
        page=i;
        for(int j=0;j<3;j++){
            pages[j].setVisibility(i==j?View.VISIBLE:View.GONE);
            captions[j].setTextColor(i==j?BLUE:MUTED);
            tabs[j].setSelected(i==j);glyphs[j].invalidate();
        }
        title.setText(new String[]{"噜咪","测光","设置"}[i]);
    }
    LinearLayout row(LinearLayout p,int top){
        LinearLayout l=new LinearLayout(this);l.setGravity(Gravity.CENTER_VERTICAL);add(p,l,-2,top);return l;
    }
    void flex(View v,int right){
        LinearLayout.LayoutParams lp=(LinearLayout.LayoutParams)v.getLayoutParams();
        lp.width=0;lp.weight=1;lp.rightMargin=px(right);
    }
    void wrap(View v){v.getLayoutParams().width=-2;}
    TextView heading(LinearLayout p,String name){
        TextView t=label(p,name,17,WHITE,0);t.setTypeface(Typeface.DEFAULT_BOLD);return t;
    }
    void chrome(Bundle state){
        LinearLayout root=new LinearLayout(this);root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(INK);
        LinearLayout h=row(root,0);h.setPadding(px(21),px(14),px(21),px(6));
        title=label(h,"噜咪",26,WHITE,0);title.setTypeface(Typeface.DEFAULT_BOLD);wrap(title);
        TextView brand=label(h,"  LUMI",12,BLUE,3);brand.setLetterSpacing(.18f);flex(brand,0);
        badge=label(h,"DC-S5",12,MUTED,0);wrap(badge);badge.setBackground(bg(SOFT,20));
        badge.setPadding(px(12),px(5),px(12),px(5));
        FrameLayout content=new FrameLayout(this);root.addView(content,new LinearLayout.LayoutParams(-1,0,1));
        View line=new View(this);line.setBackgroundColor(0xff242630);add(root,line,1,0);
        LinearLayout nav=row(root,0);nav.setBackgroundColor(0xff101116);nav.setPadding(0,px(4),0,px(6));
        for(int i=0;i<3;i++){
            final int j=i;
            ScrollView sc=pages[i]=new ScrollView(this);sc.setVerticalScrollBarEnabled(false);
            content.addView(sc,new FrameLayout.LayoutParams(-1,-1));
            LinearLayout col=new LinearLayout(this);col.setOrientation(LinearLayout.VERTICAL);
            col.setPadding(px(18),0,px(18),px(26));sc.addView(col);
            LinearLayout t=tabs[i]=new LinearLayout(this);t.setGravity(Gravity.CENTER);
            t.setOrientation(LinearLayout.VERTICAL);add(nav,t,61,0);flex(t,0);
            glyphs[i]=new NavGlyph(i);add(t,glyphs[i],31,0);
            captions[i]=label(t,new String[]{"拍摄","测光","设置"}[i],12,MUTED,1);
            captions[i].setGravity(Gravity.CENTER);t.setOnClickListener(v->tab(j));
        }
        setContentView(root);tab(state==null?0:state.getInt("tab",0));
    }
    protected void onSaveInstanceState(Bundle b){b.putInt("tab",page);super.onSaveInstanceState(b);}
    LinearLayout column(int i){return (LinearLayout)pages[i].getChildAt(0);}
    private void visionCards(){
        android.app.Dialog dialog=new android.app.Dialog(this,android.R.style.Theme_Material_NoActionBar_Fullscreen);
        View chart=new View(this){
            int index;
            final int[] colors={0xffea3035,0xff194cf0,0xff1bb35c};
            final Paint brush=new Paint(Paint.ANTI_ALIAS_FLAG);
            { setKeepScreenOn(true);
              setContentDescription("视觉测试卡，轻点换色，第三张再次轻点退出");
              setOnClickListener(v->{if(index==2)dialog.dismiss();else{index++;invalidate();}});
            }
            @Override protected void onDraw(Canvas c){
                int w=getWidth(),h=getHeight();
                c.drawColor(colors[index]);
                brush.setColor(colors[(index+1)%3]);c.drawRect(w/2f,0,w,h,brush);
                brush.setColor(0xff121419);c.drawRect(0,0,w,h*0.095f,brush);
                brush.setTextAlign(Paint.Align.CENTER);
                brush.setTextSize(Math.min(w/23f,h/21f));brush.setColor(Color.WHITE);
                c.drawText((index+1)+" / 3    "+(index==2?"拍完轻点退出":"拍完轻点换色"),w/2f,h*0.063f,brush);
                for(int k=0;k<5;k++){
                    int v=k*63;brush.setColor(Color.rgb(v,v,v));
                    c.drawRect(w*k/5f,h*0.87f,w*(k+1)/5f,h,brush);
                }
            }
        };
        dialog.setContentView(chart);
        dialog.show();
    }
    protected void onCreate(Bundle state) {
        super.onCreate(state);last=new File(getFilesDir(),"last.wav");
        getWindow().setStatusBarColor(INK);getWindow().setNavigationBarColor(0xff101116);
        ap=getSharedPreferences(CameraWifi.STORE,MODE_PRIVATE);
        uiPrefs=getSharedPreferences("lumi_ui",MODE_PRIVATE);
        prefs=getSharedPreferences("assistant",MODE_PRIVATE);
        chrome(state);
        LinearLayout col=column(0),tools=column(2),meter=column(1);
        LinearLayout panel=box(col);
        GradientDrawable hero=new GradientDrawable(GradientDrawable.Orientation.TL_BR,
            new int[]{0xff242640,0xff191b2b,0xff13151f});
        hero.setCornerRadius(px(23));hero.setStroke(px(1),0xff373a57);panel.setBackground(hero);
        LinearLayout heroRow=row(panel,0),left=new LinearLayout(this);
        left.setOrientation(LinearLayout.VERTICAL);add(heroRow,left,-2,0);flex(left,0);
        device=label(left,"LUMIX    /    DC-S5",12,BLUE,0);device.setLetterSpacing(.12f);
        status=label(left,"等待连接",24,WHITE,6);status.setTypeface(Typeface.DEFAULT_BOLD);
        codeText=label(left,"",25,BLUE,3);codeText.setLetterSpacing(.14f);codeText.setVisibility(View.GONE);
        ImageView avatar=new ImageView(this);avatar.setImageResource(getResources().getIdentifier("lumi_face","drawable",getPackageName()));
        avatar.setBackground(new Orbit());avatar.setScaleType(ImageView.ScaleType.CENTER_CROP);
        heroRow.addView(avatar,new LinearLayout.LayoutParams(px(106),px(106)));
        avatar.setOnClickListener(v->v.animate().rotationBy(360).setDuration(540).start());
        hint=label(panel,"",14,0xffc9cce0,4);
        connect=button(panel,"连接相机",PRIMARY,v->{if(link!=null&&link.online)link.end("已断开");else{startLink(false);}});
        route=label(panel,"",13,BLUE,12);route.setGravity(Gravity.CENTER);
        route.setOnClickListener(v->{if(online)tab(2);else setupWifi();});
        LinearLayout live=box(col);live.setOnClickListener(v->{pinned=null;paintMeter();tab(1);});
        LinearLayout top=row(live,0);flex(heading(top,"取景快照"),0);
        TextView more=label(top,"查看测光  ›",13,BLUE,0);wrap(more);
        LinearLayout strip=row(live,15);
        mini=new Heat();strip.addView(mini,new LinearLayout.LayoutParams(px(65),px(48)));
        LinearLayout desc=new LinearLayout(this);desc.setOrientation(LinearLayout.VERTICAL);add(strip,desc,-2,0);
        flex(desc,0);desc.setPadding(px(14),0,0,0);
        scene=label(desc,"等待第一帧",16,WHITE,0);summary=label(desc,"提问时自动读取测光",13,MUTED,3);
        LinearLayout values=row(live,18);
        for(int j=0;j<4;j++){
            LinearLayout c=new LinearLayout(this);c.setOrientation(LinearLayout.VERTICAL);add(values,c,-2,0);flex(c,0);
            label(c,new String[]{"光圈","快门","ISO","焦距"}[j],12,MUTED,0);
            readings[j]=label(c,"—",15,WHITE,4);readings[j].setTypeface(Typeface.DEFAULT_BOLD);
        }
        LinearLayout assistant=box(col);
        LinearLayout bar=row(assistant,0);flex(heading(bar,"语音助手"),0);
        TextView edit=label(bar,"配置  ›",13,BLUE,0);wrap(edit);bar.setOnClickListener(v->configure());
        aiState=label(assistant,"",15,BLUE,10);
        question=label(assistant,"",15,MUTED,10);
        answer=label(assistant,"",17,WHITE,8);answer.setTextIsSelectable(true);
        resetAssistant();
        label(assistant,"长按机身 Q 说话，松开发送。短按 Q 打开快捷菜单，LVF 保留原功能。",13,MUTED,8);
        LinearLayout vision=box(col);
        heading(vision,"单张构图点评");
        reviewOnce=button(vision,"允许一次机身回放点评",PRIMARY,v->{
            DeepSeek owner=link==null?null:link.ai;
            if(owner==null||!owner.playbackEnabled())return;
            if(owner.reviewSeconds()>0){owner.armReview(false);paintPhoto();return;}
            new AlertDialog.Builder(this).setTitle("允许下一次回放点评？")
                .setMessage("60 秒内，在卡 1 的 RAW 详情页长按 Q 说话，松开后将该张缩略图、拍摄参数和语音发送给 DeepSeek，可能产生费用。仅允许一次。")
                .setNegativeButton("取消",null).setPositiveButton("允许一次",(d,w)->{
                    if(link!=null&&link.ai==owner&&link.preview.peek()==null)owner.armReview(true);
                    paintPhoto();
                }).show();
        });
        choose=button(vision,"从手机相册选择 JPEG",SOFT,v->choosePhoto());
        photo=new ImageView(this);photo.setScaleType(ImageView.ScaleType.FIT_CENTER);
        photo.setBackground(bg(0xff08090c,12));add(vision,photo,192,12);
        photoHint=label(vision,"",14,MUTED,9);
        attach=button(vision,"下一问附带这张图",PRIMARY,v->approvePhoto());
        discard=button(vision,"清除预览",SOFT,v->{
            if(link!=null){link.preview.replace(null);paintPhoto();}
        });
        paintPhoto();
        LinearLayout clip=box(col);heading(clip,"最近录音");
        wave=new Wave(this);add(clip,wave,52,10);clipText=label(clip,"尚未收到录音",14,MUTED,5);
        LinearLayout sound=row(clip,0);
        play=button(sound,"播放录音",SOFT,v->listen());flex(play,8);
        save=button(sound,"导出 WAV",SOFT,v->{
            Intent i=new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("audio/wav")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE,"S5-voice.wav");
            try {startActivityForResult(i,7);}catch(Exception e){toast("无法打开文件选择器");}
        });flex(save,0);
        label(clip,"只使用相机麦克风。新录音会覆盖上一条。",12,MUTED,10);
        LinearLayout map=box(meter);
        LinearLayout mh=row(map,0);flex(heading(mh,"分区亮度"),0);wrap(label(mh,"12 × 12",13,BLUE,0));
        meterTime=label(map,"",13,MUTED,6);
        heat=new Heat();add(map,heat,218,15);
        notes=label(map,"",17,WHITE,14);
        details=label(map,"",14,MUTED,7);
        example=button(map,"查看测光示例",SOFT,v->{
            pinned=pinned==null?exampleMeter():null;paintMeter();
        });
        label(map,"按横拍方向排列，颜色越浅代表相对越亮。此图无法判定高光是否溢出。",13,MUTED,12);
        LinearLayout track=box(meter);heading(track,"本次连接");
        counters=label(track,"",13,MUTED,5);
        recent=new LinearLayout(this);recent.setOrientation(LinearLayout.VERTICAL);add(track,recent,-2,0);
        LinearLayout net=box(tools);heading(net,"相机与网络");
        routeHint=label(net,"",14,MUTED,9);
        network=button(net,"设置专用 Wi-Fi",PRIMARY,v->setupWifi());
        if(Build.VERSION.SDK_INT<29)network.setVisibility(View.GONE);
        notification=button(net,"允许后台连接通知",SOFT,v->{
            if(Build.VERSION.SDK_INT>=33)requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},46);
        });
        LinearLayout ai=box(tools);heading(ai,"语音与回答");
        label(ai,"本地模式只分析测光，不识别语音。启用 DeepSeek 后可用移动数据转写、问答及按需朗读。",14,MUTED,8);
        settings=button(ai,"设置 DeepSeek",SOFT,v->configure());
        LinearLayout logBox=box(tools);heading(logBox,"自动诊断");
        logSession=new CheckBox(this);logSession.setText("连接期间自动记录");logSession.setTextColor(WHITE);
        logSession.setChecked(uiPrefs.getBoolean("log",true));
        logSession.setOnCheckedChangeListener((b,on)->uiPrefs.edit().putBoolean("log",on).apply());
        add(logBox,logSession,-2,8);
        label(logBox,"空闲取景时约每 32 秒采集参数和分区亮度，同时记录连接、延迟与用量。仅存本机，不含录音、问答、密码或密钥。关闭后仅在提问时读取测光。",13,MUTED,4);
        diagnosis=label(logBox,"",14,BLUE,10);
        storage=label(logBox,"",13,MUTED,8);
        LinearLayout data=row(logBox,0);
        flex(button(data,"导出日志",SOFT,v->exportLog()),8);
        flex(button(data,"清理日志",SOFT,v->clearLogs()),0);
        LinearLayout lab=box(tools);heading(lab,"开发测试");
        label(lab,"语音回传测试不会调用云端服务或接收照片。",13,MUTED,7);
        demo=button(lab,"测试语音回传",SOFT,v->{tab(0);startLink(true);});
        label(lab,"视觉诊断 · 手机无需连接热点。相机开启视觉诊断后退出菜单，对准色块。每张停留 5 秒，拍一张后轻点手机换色。三张拍完进相册。",13,MUTED,14);
        button(lab,"打开三张视觉测试卡",SOFT,v->visionCards());
        label(lab,"从最新照片开始，每隔 2 秒按一次方向键。左、左、右、右、左、右。退出回放，在机身结束诊断并等待已保存。",13,MUTED,10);
        label(tools,"LUMI    /    0.7.6      ·      DC-S5",12,MUTED,21).setGravity(Gravity.CENTER);
        updateClip();paintMeter();refreshTools();
    }
    void choosePhoto(){
        if(loadingPhoto)return;
        if(link==null||link.phase!=LinkPhase.READY){toast("请先完成相机配对");return;}
        if(Build.VERSION.SDK_INT<26){toast("选图需要 Android 8 或更新版本");return;}
        if(link.ai!=null)link.ai.armReview(false);
        pickerOwner=link;pickerGeneration=link.generation;pickerToken++;
        // Revoke before leaving the app, even if the user cancels the new selection.
        link.preview.replace(null);paintPhoto();
        try{
            startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("image/jpeg")
                .putExtra(Intent.EXTRA_LOCAL_ONLY,true),19);
        }catch(ActivityNotFoundException e){pickerOwner=null;toast("未找到系统选图器");}
    }
    void readSelection(android.net.Uri uri){
        LinkService owner=pickerOwner;pickerOwner=null;
        final int gen=pickerGeneration;
        final long token=pickerToken;
        if(owner==null||owner.generation!=gen||owner.phase!=LinkPhase.READY||
            !"content".equals(uri.getScheme())){toast("连接已变化，请重新选图");return;}
        loadingPhoto=true;paintPhoto();
        new Thread(()->{
            try(InputStream in=getContentResolver().openInputStream(uri)){
                if(in==null)throw new IOException();
                Preview picked=new Preview(in,token);
                runOnUiThread(()->{
                    if(isDestroyed()||token!=pickerToken)return;
                    loadingPhoto=false;
                    if(owner.generation!=gen||owner.phase!=LinkPhase.READY){paintPhoto();return;}
                    owner.preview.replace(picked);owner.changed();
                });
            }catch(IOException|RuntimeException e){
                runOnUiThread(()->{
                    if(isDestroyed()||token!=pickerToken)return;
                    loadingPhoto=false;paintPhoto();
                    if(owner.generation==gen)toast("无法读取，请选 32 MB 以内、长边不超过 8192 像素的 JPEG");
                });
            }
        },"LumiPhoto").start();
    }
    void approvePhoto(){
        if(link==null||link.ai==null)return;
        Preview p=link.preview.peek();if(p==null)return;
        if(link.preview.approved(android.os.SystemClock.elapsedRealtime())){
            link.preview.revoke(p);paintPhoto();return;
        }
        new AlertDialog.Builder(this).setTitle("下一问发送这张预览？")
            .setMessage("60 秒内下一次长按 Q 提问时，将缩略图、拍摄参数和问题发给 DeepSeek，可能产生费用。请核对照片。")
            .setNegativeButton("取消",null).setPositiveButton("允许一次",(d,w)->{
                if(link==null||link.ai==null||!link.preview.approve(p,android.os.SystemClock.elapsedRealtime()))
                    toast("照片已改变或连接已断开，请重新确认");
                paintPhoto();
            }).show();
    }
    void paintPhoto(){
        photo.removeCallbacks(photoTick);
        Preview p=link==null?null:link.preview.peek();
        boolean ready=p!=null&&link.ai!=null;
        int left=ready?link.preview.remaining(android.os.SystemClock.elapsedRealtime()):0;
        boolean armed=left>0,busy=ready&&link.preview.busy();
        boolean playback=link!=null&&link.phase==LinkPhase.READY&&link.ai!=null&&link.ai.playbackEnabled()&&!loadingPhoto;
        int seconds=playback?link.ai.reviewSeconds():0;
        reviewOnce.setVisibility(playback&&p==null?View.VISIBLE:View.GONE);
        reviewOnce.setText(seconds>0?"撤销回放授权 · "+seconds+" 秒":"允许一次机身回放点评");
        if((armed||seconds>0)&&photo.isAttachedToWindow())photo.postDelayed(photoTick,1000);
        choose.setEnabled(!loadingPhoto&&!busy);
        choose.setText(loadingPhoto?"正在读取照片…":p==null?"从手机相册选择 JPEG":"换一张照片");
        photo.setImageBitmap(p==null?null:p.bitmap);
        photo.setVisibility(p==null?View.GONE:View.VISIBLE);
        discard.setVisibility(p==null?View.GONE:View.VISIBLE);
        discard.setText(busy?"取消点评":"清除预览");
        attach.setVisibility(ready&&!busy?View.VISIBLE:View.GONE);
        attach.setText(armed?"撤销本次授权":"下一问附带这张图");
        photoHint.setText(loadingPhoto?"正在本机生成缩略图，不会自动上传。":p==null?"PB03 回放需在语音设置中开启并重新连接。卡 1 RAW 详情页显示编号后长按 Q，松开发送。也可从手机选图。":
            p.label+"  ·  "+p.bitmap.getWidth()+"×"+p.bitmap.getHeight()+"\n"+p.settings+"\n"+
            (busy?"本次提问已绑定这张照片。取消后将丢弃结果，已发送的数据无法撤回。":
             armed?"剩余 "+left+" 秒 · 回到拍摄取景，长按 Q 说话并松开，需在倒计时内开始接收录音。":
             ready?"仅本机预览，确认后随下一问上传缩略图和参数。":"本地预览。请启用 DeepSeek 后重新连接并选图。"));
    }
    void exportLog(){
        if(online){toast("请先断开连接");return;}
        if(FieldLog.size(this)==0){toast("尚无日志");return;}
        Intent i=new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("application/octet-stream")
            .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE,FieldLog.FILE);
        try{startActivityForResult(i,8);}catch(Exception e){toast("无法打开文件选择器");}
    }
    void clearLogs(){
        if(online){toast("请先断开连接");return;}
        new AlertDialog.Builder(this).setTitle("清理诊断日志？").setMessage("将删除与 0.6 共用的滚动诊断日志。录音和设置会保留。")
            .setNegativeButton("取消",null).setPositiveButton("清理",(d,w)->{
                if(!online)toast(FieldLog.clearFiles(this)?"已清理":"清理失败");refreshTools();
            }).show();
    }
    void refreshTools(){
        String r=CameraWifi.route(this);
        boolean direct=ap.getBoolean("direct",false),occupied=r.startsWith("相机热点");
        route.setText((direct?"专用 Wi-Fi":"手动 Wi-Fi")+"   ·   "+(occupied?"热点占用默认网络":r.replace("默认网络 · ","")));
        route.setTextColor(occupied?0xffffbd80:BLUE);
        routeHint.setText(occupied?"相机热点正在占用默认网络。先断开本次连接，在系统 WLAN 关闭该热点自动连接并断开，再启用专用 Wi-Fi。":
            direct?"已配置专用 Wi-Fi。在机身「lumi助手」开启助手与热点，保持移动数据开启，在拍摄页发起连接。":
            "建议启用专用 Wi-Fi，让相机使用独立连接。手机保持移动数据开启，无需在系统 WLAN 连接相机。");
        FieldLog log=link==null?null:link.diagnostic;
        diagnosis.setText(log==null?(online?"本次未记录":"断开后可导出或清理"):log.failed?"日志写入失败，请检查存储":
            "心跳 "+log.heartbeats+"   ·   熄屏 "+log.screenOff+"   ·   热点占用 "+log.hotspot+"\n最近心跳间隔 "+log.interval+" ms");
        storage.setText(String.format(Locale.US,"本机 %.1f KB   ·   两份滚动日志，每份约 2 MB",FieldLog.size(this)/1024.0));
        notification.setVisibility(Build.VERSION.SDK_INT>=33&&checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=0?View.VISIBLE:View.GONE);
    }
    Meter exampleMeter(){
        try{
            StringBuilder s=new StringBuilder();
            for(int j=0;j<144;j++){
                double d=Math.pow((j%12-8.6)/2.2,2)+Math.pow((j/12-2.1)/2.5,2);
                s.append(String.format(Locale.US,"%04x",(int)(10+1450*Math.exp(-d)+22*(11-j/12))));
            }
            return new Meter(new org.json.JSONObject().put("z",s.toString()).put("prog",18)
                .put("av",1279).put("tvx",2000).put("isox",400).put("focal",35),"示例");
        }catch(Exception ex){return null;}
    }
    String clock(Meter m){
        return new java.text.SimpleDateFormat("HH:mm:ss",Locale.US).format(new java.util.Date(m.when));
    }
    void paintMeter(){
        mini.set(latest);
        scene.setText(latest==null?"等待第一帧":latest.area+"   ·   "+clock(latest));
        summary.setText(latest==null?"提问时自动读取测光":latest.info());
        for(int i=0;i<4;i++)readings[i].setText(latest==null?"—":latest.values[i]);
        Meter m=pinned==null?latest:pinned;
        heat.set(m);
        meterTime.setText(m==null?"等待相机数据":"示例".equals(m.source)?"示例数据  ·  未写入日志":
            m.source+"   ·   "+clock(m)+(pinned==null?"   ·   最近一帧":"   ·   已固定"));
        notes.setText(m==null?"提问时自动读取测光":m.advice);
        details.setText(m==null?"开启自动诊断后，空闲取景也会刷新。":
            m.compact()+"\n"+m.info()+(m.lens.isEmpty()?"":"\n"+m.lens)+(m.valid?"\n原始峰值 "+m.peak+(m.dominance==0?"":"   ·   最亮分区占比 "+m.dominance+"%"):""));
        example.setText(pinned!=null?(latest==null?"关闭示例":"返回最近一帧"):"查看测光示例");
        counters.setText(link==null||link.readings.isEmpty()?"尚无快照":"共 "+link.readingCount+" 条，保留最近 24 条，点按固定查看");
        recent.removeAllViews();
        if(link!=null)for(Meter entry:link.readings){
            TextView t=label(recent,clock(entry)+"    "+entry.source+"    "+entry.area,14,entry==pinned?BLUE:WHITE,6);
            t.setPadding(px(12),px(12),px(10),px(12));t.setBackground(bg(SOFT,12));
            t.setOnClickListener(v->{pinned=entry;paintMeter();pages[1].scrollTo(0,0);});
        }
    }
    final class Heat extends View {
        final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
        Meter m;
        Heat(){super(Main.this);}
        void set(Meter value){m=value;invalidate();}
        protected void onDraw(Canvas c){
            float dx=getWidth()/12f,dy=getHeight()/12f,g=Math.min(dx,dy)*.07f;
            for(int i=0;i<144;i++){
                int color=0xff292c37;
                if(m!=null&&m.valid){
                    double z=m.peak==0?0:m.dominance==0?.35:Math.sqrt(Math.max(0,m.cells[i]-m.floor)/(double)(m.peak-m.floor));
                    color=Color.rgb((int)(24+185*z*z),(int)(30+199*z),(int)(52+203*z));
                }
                paint.setColor(color);
                float x=i%12*dx,y=i/12*dy;
                c.drawRoundRect(x+g,y+g,x+dx-g,y+dy-g,2*g,2*g,paint);
            }
        }
    }
    final class NavGlyph extends View {
        int id;
        Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
        NavGlyph(int n){super(Main.this);id=n;p.setStyle(Paint.Style.STROKE);p.setStrokeCap(Paint.Cap.ROUND);p.setStrokeWidth(1.8f);}
        protected void onDraw(Canvas c){
            c.translate(getWidth()/2f,getHeight()/2f);c.scale(px(24)/24f,px(24)/24f);
            p.setColor(page==id?BLUE:MUTED);
            if(id==0){c.drawRoundRect(-10,-6,10,9,3,3,p);c.drawCircle(0,1.4f,4,p);c.drawLine(-4,-9,4,-9,p);}
            else if(id==1){for(int i=0;i<4;i++){float x=-9+11*(i%2),y=-9+11*(i/2);c.drawRoundRect(x,y,x+7,y+7,1.6f,1.6f,p);}}
            else for(int i=0;i<3;i++){float y=(i-1)*7,x=i==1?-4:4;c.drawLine(-10,y,x-2.4f,y,p);c.drawLine(x+2.4f,y,10,y,p);c.drawCircle(x,y,2.2f,p);}
        }
    }
    final class Orbit extends android.graphics.drawable.Drawable {
        Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
        public void draw(Canvas c){
            float r=getBounds().width()/2f;
            p.setStyle(Paint.Style.STROKE);p.setStrokeWidth(px(1));p.setColor(0x406e79e2);
            c.drawCircle(r,r,.93f*r,p);c.drawCircle(r,r,.76f*r,p);
            p.setStyle(Paint.Style.FILL);p.setColor(BLUE);c.drawCircle(r*.27f,r*.425f,px(3),p);
            c.drawCircle(r*1.55f,r*1.75f,px(2),p);
        }
        public void setAlpha(int a){}
        public void setColorFilter(ColorFilter f){}
        public int getOpacity(){return PixelFormat.TRANSLUCENT;}
    }
    boolean enabled(){return prefs.contains("key")&&prefs.getBoolean("enabled",false);}
    void show(TextView label,String value){
        if(value==null)return;
        label.setText(value);label.setVisibility(value.isEmpty()?View.GONE:View.VISIBLE);
    }
    void resetAssistant(){
        aiState.setText(enabled()?"DeepSeek   ·   "+(prefs.getBoolean("remote",false)?"云端朗读":"系统离线朗读"):"本地测光   ·   未开启语音问答");
        show(question,"");show(answer,"");
    }
    void setupWifi(){
        if(online){toast("请先断开相机");return;}
        LinearLayout p=new LinearLayout(this);p.setOrientation(LinearLayout.VERTICAL);
        p.setPadding(px(20),px(6),px(20),px(6));
        label(p,"先在系统 WLAN 断开相机并关闭它的自动连接。保持 Wi-Fi 和移动数据开启。由本应用发起连接，其他应用可继续使用原网络。",14,MUTED,4);
        EditText ssid=new EditText(this);ssid.setSingleLine();ssid.setHint("相机「热点名称/密码」中的名称");
        ssid.setText(ap.getString("ssid",""));add(p,ssid,52,8);
        EditText pass=new EditText(this);pass.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD);
        pass.setSingleLine();pass.setSaveEnabled(false);pass.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        pass.setHint(ap.contains("key")?"密码已保存，留空沿用":"热点密码");add(p,pass,52,4);
        CheckBox secure=new CheckBox(this);secure.setText("WPA3（取消勾选使用 WPA2）");
        secure.setChecked(ap.getBoolean("wpa3",true));add(p,secure,-2,4);
        label(p,"按相机热点状态选择加密方式。密码加密保存在手机。切回手动会清除热点信息。",13,MUTED,5);
        ScrollView sc=new ScrollView(this);sc.addView(p);
        AlertDialog dialog=new AlertDialog.Builder(this).setTitle("相机专用 Wi-Fi").setView(sc)
            .setPositiveButton("启用",null).setNegativeButton("取消",null)
            .setNeutralButton("切回手动",(d,w)->{
                try{Vault.clear(ap,Vault.WIFI);}catch(Exception e){toast("清除热点信息失败");}
                if(link!=null)renderLink();
            }).create();
        dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        dialog.setOnDismissListener(d->pass.setText(""));dialog.show();
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{
            String id=ssid.getText().toString().trim(),pw=pass.getText().toString();
            if(id.isEmpty()||id.getBytes(java.nio.charset.StandardCharsets.UTF_8).length>32){ssid.setError("请检查热点名称");return;}
            if(!pw.matches("[ -~]{8,63}")&&!(pw.isEmpty()&&ap.contains("key"))){pass.setError("请检查热点密码");return;}
            try{
                boolean wpa3=secure.isChecked();
                if(pw.isEmpty())pw=Vault.load(ap,Vault.WIFI);
                CameraWifi.request(id,pw,wpa3);
                Vault.save(ap,pw,Vault.WIFI);
                if(!ap.edit().putString("ssid",id).putBoolean("wpa3",wpa3).putBoolean("direct",true).commit())throw new IOException();
                dialog.dismiss();if(link!=null)renderLink();
            }catch(Exception e){toast("保存失败，请检查热点信息");}
        });
    }
    void configure(){
        if(online){toast("请先断开相机连接");return;}
        LinearLayout p=new LinearLayout(this);p.setOrientation(LinearLayout.VERTICAL);
        p.setPadding(px(22),px(8),px(22),px(4));
        label(p,"开启后，新录音会通过移动数据发给 DeepSeek 转写并回答，天气等问题可能触发联网搜索。服务按量计费。密钥加密保存在本机。",14,MUTED,4);
        boolean saved=prefs.contains("key");
        EditText key=new EditText(this);
        key.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD);
        key.setHint(saved?"已保存，留空沿用原密钥":"DeepSeek API Key");key.setSingleLine();
        key.setSaveEnabled(false);
        if(android.os.Build.VERSION.SDK_INT>=26)key.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        add(p,key,56,10);
        CheckBox use=new CheckBox(this);use.setText("开启语音问答");use.setChecked(!saved||enabled());add(p,use,-2,8);
        CheckBox pb=new CheckBox(this);pb.setText("PB03 机身回放点评（需新版插件，重连生效）");
        pb.setChecked(prefs.getBoolean("pb03",false));add(p,pb,-2,4);
        CheckBox remote=new CheckBox(this);remote.setText("用 DeepSeek 云端朗读（另计费）");
        remote.setChecked(prefs.getBoolean("remote",false));add(p,remote,-2,4);
        label(p,"默认使用系统离线中文语音。仅当相机请求朗读时合成，声音由机身播放。",13,MUTED,4);
        ScrollView sc=new ScrollView(this);sc.addView(p);
        AlertDialog.Builder builder=new AlertDialog.Builder(this).setTitle("设置 DeepSeek").setView(sc)
            .setPositiveButton("保存",null).setNegativeButton("取消",null);
        if(saved)builder.setNeutralButton("清除密钥",(d,w)->{
            try{Vault.clear(prefs);}catch(Exception e){toast("清除异常，请检查设置");}
            resetAssistant();renderLink();
        });
        AlertDialog dialog=builder.create();
        dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        dialog.setOnDismissListener(d->key.setText(""));
        dialog.show();
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{
            String k=key.getText().toString().trim();
            if(k.isEmpty()&&use.isChecked()&&!saved){key.setError("请填写密钥");return;}
            if(!k.isEmpty()&&!k.matches("[!-~]{12,512}")){key.setError("请检查密钥格式");return;}
            try{
                if(!k.isEmpty())Vault.save(prefs,k);
                if(use.isChecked()&&!Vault.load(prefs).matches("[!-~]{12,512}"))throw new IOException();
                if(!prefs.edit().putBoolean("pb03",pb.isChecked()).putBoolean("enabled",use.isChecked()).putBoolean("remote",remote.isChecked()).commit())throw new IOException();
                resetAssistant();dialog.dismiss();renderLink();
            }catch(Exception e){toast("密钥保存或读取失败，请重新填写");}
        });
    }
    void updateClip() {
        stopAudio();
        boolean ok=last.length()>44;
        play.setEnabled(ok);save.setEnabled(ok);play.setAlpha(ok?1f:.45f);save.setAlpha(ok?1f:.45f);
        if(ok)clipText.setText(String.format(Locale.US,"%.2f 秒   ·   48 kHz   ·   单声道",(last.length()-44)/96000.0));
        wave.load();
    }
    void toast(String s){Toast.makeText(this,s,Toast.LENGTH_SHORT).show();}
    void stopAudio(){
        if(player!=null){player.release();player=null;play.setText("播放录音");}
    }
    void listen(){
        if(player!=null){stopAudio();return;}
        try{
            player=new MediaPlayer();player.setDataSource(last.getAbsolutePath());
            player.setOnCompletionListener(m->stopAudio());player.prepare();player.start();
            play.setText("停止播放");
        }catch(Exception e){stopAudio();toast("播放失败");}
    }
    LinkService link;
    boolean bound;
    int lastClip=-1;
    final ServiceConnection binding=new ServiceConnection(){
        public void onServiceConnected(ComponentName name,android.os.IBinder service){
            link=((LinkService.Local)service).owner();
            link.observer=Main.this::renderLink;lastClip=-1;renderLink();
            if(pendingStart){pendingStart=false;startLink(pendingTest);}
        }
        public void onServiceDisconnected(ComponentName name){
            link=null;online=false;status.setText("连接服务已停止");controls(false);
        }
    };
    void controls(boolean ready){
        network.setEnabled(ready);
        connect.setEnabled(ready);demo.setEnabled(ready);settings.setEnabled(ready);
    }
    void renderLink(){
        LinkService l=link;if(l==null)return;
        controls(true);
        online=l.online;
        status.setText(l.status);show(codeText,l.pin);
        connect.setText(online?(l.phase==LinkPhase.READY?"断开连接":"取消连接"):enabled()?"连接相机   ·   DeepSeek":"连接相机   ·   本地测光");
        if(!sessionKey.equals(String.valueOf(l.generation))){
            sessionKey=String.valueOf(l.generation);
            if(online)pinned=null;
        }
        Meter now=l.readings.isEmpty()?null:l.readings.get(0);
        if(latest!=now){latest=now;paintMeter();}
        badge.setText(l.phase.badge);
        badge.setTextColor(online?BLUE:MUTED);
        refreshTools();
        paintPhoto();
        logSession.setEnabled(!online);
        demo.setVisibility(online?View.GONE:View.VISIBLE);
        settings.setText(online?"断开连接后可设置":"设置 DeepSeek");
        boolean direct=ap.getBoolean("direct",false);
        network.setText(direct?"专用 Wi-Fi 已启用 · 设置":"设置相机专用 Wi-Fi");
        hint.setText(online?l.phase.hint:!l.recovery.isEmpty()?l.recovery:
            direct?"在机身「lumi助手」开启助手与热点，直接点连接，允许系统弹窗。":"在机身「lumi助手」开启助手与热点。初次使用建议先设置专用 Wi-Fi。");
        if(l.assistant.isEmpty())resetAssistant();else aiState.setText(l.assistant);
        show(question,l.question);show(answer,l.answer);
        if(lastClip!=l.clips){lastClip=l.clips;updateClip();}
    }
    void startLink(boolean test){
        if(link==null||link.online)return;
        if(Build.VERSION.SDK_INT>=29&&!ap.getBoolean("direct",false)&&!uiPrefs.getBoolean("manual",false)){
            new AlertDialog.Builder(this).setTitle("选择相机连接方式")
                .setMessage("推荐专用 Wi-Fi，减少相机热点占用默认网络的机会。若已在系统 WLAN 连接相机，可继续手动连接。")
                .setPositiveButton("设置专用 Wi-Fi",(d,w)->setupWifi())
                .setNegativeButton("继续手动连接",(d,w)->{uiPrefs.edit().putBoolean("manual",true).apply();startLink(test);}).show();
            return;
        }
        if(ap.getBoolean("direct",false)&&Build.VERSION.SDK_INT>=29){
            boolean modern=Build.VERSION.SDK_INT>=33;
            String perm=modern?Manifest.permission.NEARBY_WIFI_DEVICES:Manifest.permission.ACCESS_FINE_LOCATION;
            if(checkSelfPermission(perm)!=0){
                pendingTest=test;
                requestPermissions(modern?new String[]{perm}:new String[]{Manifest.permission.ACCESS_COARSE_LOCATION,perm},45);
                return;
            }
        }
        controls(false);
        Intent i=new Intent(this,LinkService.class).putExtra("test",test)
            .putExtra("log",logSession.isChecked());
        try{
            if(android.os.Build.VERSION.SDK_INT>=26)startForegroundService(i);else startService(i);
        }catch(RuntimeException e){controls(true);toast("无法启动连接服务");}
    }
    public void onRequestPermissionsResult(int code,String[] names,int[] results){
        super.onRequestPermissionsResult(code,names,results);
        if(code==45){
            if(results.length==0||results[results.length-1]!=0){toast("未获 Wi-Fi 连接权限，可切回手动连接");return;}
            if(link!=null)startLink(pendingTest);else pendingStart=true;
        }
    }
    protected void onStart(){
        super.onStart();controls(false);
        route.post(refreshRoute);
        bound=bindService(new Intent(this,LinkService.class),binding,BIND_AUTO_CREATE);
        if(!bound)status.setText("服务不可用，请重新打开应用");
    }
    protected void onStop(){
        route.removeCallbacks(refreshRoute);
        photo.removeCallbacks(photoTick);
        photo.setImageBitmap(null);
        if(link!=null){link.observer=null;link=null;}
        if(bound){unbindService(binding);bound=false;}
        stopAudio();super.onStop();
    }
    protected void onActivityResult(int r,int result,Intent data){
        super.onActivityResult(r,result,data);
        if(r==19){
            if(result==RESULT_OK&&data!=null&&data.getData()!=null)readSelection(data.getData());
            else pickerOwner=null;
            return;
        }
        if((r!=7&&r!=8)||result!=RESULT_OK||data==null||data.getData()==null)return;
        File source=r==8?FieldLog.path(this):last;
        new Thread(()->{
            try(OutputStream out=getContentResolver().openOutputStream(data.getData(),"wt")){
                if(out==null)throw new IOException();
                File[] parts=r==8?new File[]{new File(source.getPath()+".1"),source}:new File[]{source};
                for(File part:parts){
                    if(!part.exists()&&!part.equals(source))continue;
                    try(InputStream in=new FileInputStream(part)){
                        byte[] b=new byte[16384];int n;while((n=in.read(b))!=-1)out.write(b,0,n);
                    }
                }
            }catch(Exception e){runOnUiThread(()->toast("导出失败"));return;}
            runOnUiThread(()->toast("已导出"));
        }).start();
    }
    final class Wave extends View {
        Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
        float[] peaks=new float[76];
        Wave(Context c){super(c);}
        void load(){
            java.util.Arrays.fill(peaks,0);
            if(last.length()>44 && last.length()<=1152044)try(DataInputStream f=new DataInputStream(new BufferedInputStream(new FileInputStream(last)))){
                int ns=(int)((last.length()-44)/2);f.skipBytes(44);
                for(int i=0;i<ns;i++){
                    float a=Math.abs((int)Short.reverseBytes(f.readShort()))/32768f;
                    int k=i*peaks.length/ns;peaks[k]=Math.max(peaks[k],a);
                }
            }catch(IOException ignored){}
            invalidate();
        }
        protected void onDraw(Canvas c){
            float step=getWidth()/(float)peaks.length,mid=getHeight()*.5f;
            p.setStrokeWidth(step*.58f);p.setStrokeCap(Paint.Cap.ROUND);
            for(int i=0;i<peaks.length;i++){
                p.setColor(peaks[i]>0?BLUE:0xff464858);float h=1+mid*.88f*(float)Math.sqrt(peaks[i]);
                c.drawLine((i+.5f)*step,mid-h,(i+.5f)*step,mid+h,p);
            }
        }
    }
}
