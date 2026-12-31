package cn.s5.voice;

/** The receiver reserves at the voice header, never after audio download.
 * Only the receiver calls reserve/finish. UI changes always invalidate a reservation. */
class PhotoSlot<T> {
    private T current,approved,inFlight;
    private long deadline;
    synchronized void replace(T next){
        current=next;approved=null;inFlight=null;deadline=0;
    }
    synchronized T peek(){return current;}
    synchronized int remaining(long now){
        if(now>=deadline)approved=null;
        return approved==null?0:(int)((deadline-now+999)/1000);
    }
    synchronized boolean approved(long now){return remaining(now)>0;}
    synchronized boolean approve(T image,long now){
        if(image==null||image!=current||inFlight!=null)return false;
        approved=image;deadline=now+60000L;return true;
    }
    synchronized boolean revoke(T image){
        if(image==null||image!=current||approved!=image)return false;
        approved=null;deadline=0;return true;
    }
    synchronized T reserve(long now){
        if(!approved(now)||inFlight!=null)return null;
        inFlight=approved;approved=null;deadline=0;
        return inFlight;
    }
    synchronized boolean busy(){return inFlight!=null;}
    synchronized boolean valid(T image){return image!=null&&inFlight==image;}
    synchronized boolean finish(T image){
        if(!valid(image))return false;
        replace(null);return true;
    }
}
