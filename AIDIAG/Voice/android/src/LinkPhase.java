package cn.s5.voice;

import java.net.SocketTimeoutException;

/** One instance per transport. Pairing is complete only after Receiver validates RDY. */
enum LinkPhase {
    IDLE("未连接",""),
    WIFI("1/3 热点","等待手机接入相机热点。请保持机身助手开启。"),
    SOCKET("2/3 相机","已接入热点，正在联系相机。机身应显示「等待手机」。"),
    CHECK("3/3 配对","核对两端的六位码。一致时，在相机上选「配对码一致，允许连接」。"),
    READY("已连接","长按 Q 说话，松开发送。短按 Q 打开快捷菜单。");

    final String badge,hint;
    LinkPhase(String badge,String hint){this.badge=badge;this.hint=hint;}
    String failure(Exception e){
        boolean timeout=e instanceof SocketTimeoutException;
        if(this==WIFI)return e instanceof CameraWifi.Problem?e.getMessage():"请先连接相机热点";
        if(this==SOCKET)return timeout?"联系相机超时":"未连上机身助手";
        if(this==CHECK)return timeout?"配对确认超时":"配对未完成";
        return timeout?"相机响应超时":"会话已中断";
    }
    String recovery(){
        if(this==WIFI)return "检查相机热点和手机 Wi-Fi。使用专用连接时，请允许系统弹窗。";
        if(this==SOCKET)return "检查相机「lumi助手」是否显示「等待手机」，再点连接。";
        if(this==CHECK)return "机身尚未确认本次连接。请等机身回到「等待手机」再连接，核对新配对码。";
        return "确认相机仍开机、热点可用，等机身显示「等待手机」后重新连接。";
    }
}
