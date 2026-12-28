package cn.s5.voice;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.content.SharedPreferences;
import android.util.Base64;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

final class Vault {
    private static final String NAME="s5voice_deepseek_1";
    static KeyStore store() throws Exception {
        KeyStore ks=KeyStore.getInstance("AndroidKeyStore");ks.load(null);return ks;
    }
    static final String WIFI="s5voice_ap_1";
    static void clear(SharedPreferences p) throws Exception {
        clear(p,NAME);
    }
    static void clear(SharedPreferences p,String alias) throws Exception {
        if(!p.edit().clear().commit())throw new java.io.IOException();
        KeyStore ks=store();if(ks.containsAlias(alias))ks.deleteEntry(alias);
    }
    static void save(SharedPreferences p,String key) throws Exception {
        save(p,key,NAME);
    }
    static void save(SharedPreferences p,String key,String alias) throws Exception {
        KeyStore ks=store();
        if(!ks.containsAlias(alias)){
            KeyGenerator g=KeyGenerator.getInstance("AES","AndroidKeyStore");
            g.init(new KeyGenParameterSpec.Builder(alias,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
                    .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                    .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256).build());
            g.generateKey();
        }
        Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.ENCRYPT_MODE,(SecretKey)ks.getKey(alias,null));
        byte[] data=c.doFinal(key.getBytes(StandardCharsets.UTF_8));
        if(!p.edit().putString("iv",Base64.encodeToString(c.getIV(),Base64.NO_WRAP))
                .putString("key",Base64.encodeToString(data,Base64.NO_WRAP)).commit())throw new java.io.IOException();
    }
    static String load(SharedPreferences p) throws Exception {
        return load(p,NAME);
    }
    static String load(SharedPreferences p,String alias) throws Exception {
        Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.DECRYPT_MODE,store().getKey(alias,null),
                new GCMParameterSpec(128,Base64.decode(p.getString("iv",""),Base64.NO_WRAP)));
        return new String(c.doFinal(Base64.decode(p.getString("key",""),Base64.NO_WRAP)),StandardCharsets.UTF_8);
    }
}
