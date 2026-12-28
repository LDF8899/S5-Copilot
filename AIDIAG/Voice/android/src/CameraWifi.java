package cn.s5.voice;

import android.content.*;
import android.net.*;
import android.net.wifi.*;
import android.os.Build;
import java.io.*;
import java.util.concurrent.*;

/** Local-only network held by this session. Never bind the entire app or change global routing. */
final class CameraWifi {
    static final String STORE="camera_wifi";
    final ConnectivityManager cm;
    final SharedPreferences prefs;
    ConnectivityManager.NetworkCallback callback;
    boolean closed;
    final CountDownLatch ready=new CountDownLatch(1);
    volatile Network selected;
    CameraWifi(Context ctx){
        cm=ctx.getSystemService(ConnectivityManager.class);
        prefs=ctx.getSharedPreferences(STORE,Context.MODE_PRIVATE);
    }
    static boolean cameraAddress(LinkProperties props){
        if(props==null)return false;
        for(LinkAddress a:props.getLinkAddresses())
            if(a.getAddress().getHostAddress().startsWith("192.168.54."))return true;
        return false;
    }
    static String route(Context ctx){
        ConnectivityManager m=ctx.getSystemService(ConnectivityManager.class);
        Network n=m.getActiveNetwork();
        NetworkCapabilities c=n==null?null:m.getNetworkCapabilities(n);
        if(c==null)return "系统默认网络暂不可用";
        if(cameraAddress(m.getLinkProperties(n)))return "相机热点正占用默认网络，请先在 WLAN 断开";
        String medium=c.hasTransport(NetworkCapabilities.TRANSPORT_VPN)?"VPN":
            c.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR)?"移动数据":
            c.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)?"其他 Wi-Fi":"其他网络";
        return "默认网络 · "+medium+(c.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)?"":"（未验证）");
    }
    static NetworkRequest request(String ssid,String pass,boolean wpa3){
        WifiNetworkSpecifier.Builder ap=new WifiNetworkSpecifier.Builder().setSsid(ssid);
        if(wpa3)ap.setWpa3Passphrase(pass);else ap.setWpa2Passphrase(pass);
        return new NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI)
            .removeCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET).setNetworkSpecifier(ap.build()).build();
    }
    static final class Problem extends IOException {Problem(String s){super(s);}}
    Network open() throws Exception {
        if(Build.VERSION.SDK_INT<29)throw new Problem("本机仅支持手动连接");
        Network current=cm.getActiveNetwork();
        if(current!=null&&cameraAddress(cm.getLinkProperties(current)))
            throw new Problem("请先在 WLAN 断开相机并关闭它的自动连接");
        NetworkRequest req;
        try{
            String pass=Vault.load(prefs,Vault.WIFI);
            req=request(prefs.getString("ssid",""),pass,prefs.getBoolean("wpa3",true));
        }catch(Exception e){throw new Problem("请重新设置相机热点");}
        synchronized(this){
            if(closed)throw new InterruptedIOException();
            callback=new ConnectivityManager.NetworkCallback(){
                public void onLinkPropertiesChanged(Network n,LinkProperties lp){
                    if(cameraAddress(lp)){selected=n;ready.countDown();}
                }
                public void onUnavailable(){ready.countDown();}
                public void onLost(Network n){if(n.equals(selected)){selected=null;ready.countDown();}}
            };
            try{cm.requestNetwork(req,callback,55000);}
            catch(SecurityException e){throw new Problem("请允许附近设备权限并开启 Wi-Fi");}
            catch(RuntimeException e){throw new Problem("系统未接受专用连接，可切回手动");}
        }
        ready.await(57,TimeUnit.SECONDS);
        Network n=selected;
        if(n==null)throw new Problem("未连上相机，请核对热点名、密码及 WPA 模式");
        return n;
    }
    synchronized void close(){
        closed=true;ready.countDown();
        if(callback!=null)try{cm.unregisterNetworkCallback(callback);}catch(RuntimeException ignored){}
        callback=null;
    }
}
