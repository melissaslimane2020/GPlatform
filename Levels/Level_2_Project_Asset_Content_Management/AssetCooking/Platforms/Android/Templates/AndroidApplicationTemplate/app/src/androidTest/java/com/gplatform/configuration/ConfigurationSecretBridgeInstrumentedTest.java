package com.gplatform.configuration;

import androidx.test.ext.junit.runners.AndroidJUnit4;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import androidx.test.platform.app.InstrumentationRegistry;

import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;

import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.util.Arrays;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

/**
 * Exercises the packaged bridge against the device's real AndroidKeyStore.
 * These tests must run as instrumentation tests on an Android device/emulator;
 * JVM-only TestSecretProtector tests are not a substitute.
 */
@RunWith(AndroidJUnit4.class)
public final class ConfigurationSecretBridgeInstrumentedTest {
    private static final String KEYSTORE = "AndroidKeyStore";
    private static final String KEY_ALIAS_V1 = "gplatform.configuration.instrumentation.secret.v1";
    private static final String KEY_ALIAS_V2 = "gplatform.configuration.instrumentation.secret.v2";

    @Before
    public void removeTestAliasesBefore() throws Exception {
        deleteAlias(KEY_ALIAS_V1);
        deleteAlias(KEY_ALIAS_V2);
    }

    @After
    public void removeTestAliasesAfter() throws Exception {
        deleteAlias(KEY_ALIAS_V1);
        deleteAlias(KEY_ALIAS_V2);
    }

    @Test
    public void encryptsAndDecryptsWithRealKeystoreAndWipesInputBuffer() throws Exception {
        byte[] plaintext = "keystore-instrumentation-secret".getBytes(StandardCharsets.UTF_8);
        byte[] expected = plaintext.clone();

        byte[] protectedBytes = ConfigurationSecretBridge.protectForInstrumentationTest(
                InstrumentationRegistry.getInstrumentation().getTargetContext(), plaintext, KEY_ALIAS_V2);

        assertTrue("AES-GCM envelope must include IV and authentication tag",
                protectedBytes.length > 12 + 16);
        assertArrayEquals("protect must wipe the supplied plaintext buffer",
                new byte[expected.length], plaintext);

        byte[] recovered = ConfigurationSecretBridge.unprotectForInstrumentationTest(
                InstrumentationRegistry.getInstrumentation().getTargetContext(),
                protectedBytes, KEY_ALIAS_V2);
        try {
            assertArrayEquals(expected, recovered);
        } finally {
            Arrays.fill(recovered, (byte) 0);
            Arrays.fill(expected, (byte) 0);
            Arrays.fill(protectedBytes, (byte) 0);
        }
    }

    @Test
    public void decryptsHistoricalV1EnvelopeAfterV2Rotation() throws Exception {
        byte[] plaintext = "historical-v1-secret".getBytes(StandardCharsets.UTF_8);
        byte[] expected = plaintext.clone();
        byte[] legacyEnvelope = encryptWithAlias(KEY_ALIAS_V1, plaintext);
        byte[] recovered = ConfigurationSecretBridge.unprotectForInstrumentationTest(
                InstrumentationRegistry.getInstrumentation().getTargetContext(),
                legacyEnvelope, KEY_ALIAS_V1);
        try {
            assertArrayEquals("V1 data must remain readable after V2 becomes the write key",
                    expected, recovered);
            byte[] newlyProtected = ConfigurationSecretBridge.protectForInstrumentationTest(
                    InstrumentationRegistry.getInstrumentation().getTargetContext(),
                    expected.clone(), KEY_ALIAS_V2);
            try {
                assertTrue("V1 and V2 aliases must remain independently addressable",
                        keyExists(KEY_ALIAS_V1) && keyExists(KEY_ALIAS_V2));
            } finally {
                Arrays.fill(newlyProtected, (byte) 0);
            }
        } finally {
            Arrays.fill(expected, (byte) 0);
            Arrays.fill(recovered, (byte) 0);
            Arrays.fill(legacyEnvelope, (byte) 0);
            Arrays.fill(plaintext, (byte) 0);
        }
    }

    @Test
    public void rejectsCiphertextTampering() throws Exception {
        byte[] plaintext = "tamper-detection".getBytes(StandardCharsets.UTF_8);
        byte[] protectedBytes = ConfigurationSecretBridge.protectForInstrumentationTest(
                InstrumentationRegistry.getInstrumentation().getTargetContext(), plaintext, KEY_ALIAS_V2);
        protectedBytes[protectedBytes.length - 1] ^= 0x01;
        try {
            assertThrows(GeneralSecurityException.class, () ->
                    ConfigurationSecretBridge.unprotectForInstrumentationTest(
                            InstrumentationRegistry.getInstrumentation().getTargetContext(),
                            protectedBytes, KEY_ALIAS_V2));
        } finally {
            Arrays.fill(protectedBytes, (byte) 0);
        }
    }

    @Test
    public void rejectsUnknownAliasAndMissingHistoricalKey() throws Exception {
        byte[] plaintext = "alias-validation".getBytes(StandardCharsets.UTF_8);
        byte[] protectedBytes = ConfigurationSecretBridge.protectForInstrumentationTest(
                InstrumentationRegistry.getInstrumentation().getTargetContext(), plaintext, KEY_ALIAS_V2);
        try {
            assertThrows(GeneralSecurityException.class, () ->
                    ConfigurationSecretBridge.unprotectForInstrumentationTest(
                            InstrumentationRegistry.getInstrumentation().getTargetContext(),
                            protectedBytes, "caller-controlled-alias"));
            assertThrows(GeneralSecurityException.class, () ->
                    ConfigurationSecretBridge.unprotectForInstrumentationTest(
                            InstrumentationRegistry.getInstrumentation().getTargetContext(),
                            protectedBytes, KEY_ALIAS_V1));
        } finally {
            Arrays.fill(protectedBytes, (byte) 0);
        }
    }

    @Test
    public void failsClosedWhenRequiredKeystoreKeyIsDeleted() throws Exception {
        byte[] plaintext = "deleted-key".getBytes(StandardCharsets.UTF_8);
        byte[] protectedBytes = ConfigurationSecretBridge.protectForInstrumentationTest(
                InstrumentationRegistry.getInstrumentation().getTargetContext(), plaintext, KEY_ALIAS_V2);
        deleteAlias(KEY_ALIAS_V2);
        try {
            assertThrows(GeneralSecurityException.class, () ->
                    ConfigurationSecretBridge.unprotectForInstrumentationTest(
                            InstrumentationRegistry.getInstrumentation().getTargetContext(),
                            protectedBytes, KEY_ALIAS_V2));
        } finally {
            Arrays.fill(protectedBytes, (byte) 0);
        }
    }

    private static byte[] encryptWithAlias(String alias, byte[] plaintext) throws Exception {
        KeyStore keyStore = KeyStore.getInstance(KEYSTORE);
        keyStore.load(null);
        SecretKey key = (SecretKey) keyStore.getKey(alias, null);
        if (key == null) {
            KeyGenerator generator = KeyGenerator.getInstance(
                    KeyProperties.KEY_ALGORITHM_AES, KEYSTORE);
            generator.init(new KeyGenParameterSpec.Builder(alias,
                    KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                    .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                    .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                    .setRandomizedEncryptionRequired(true)
                    .setKeySize(256)
                    .build());
            key = generator.generateKey();
        }
        Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.ENCRYPT_MODE, key);
        byte[] iv = cipher.getIV();
        byte[] encrypted = cipher.doFinal(plaintext);
        byte[] envelope = new byte[iv.length + encrypted.length];
        System.arraycopy(iv, 0, envelope, 0, iv.length);
        System.arraycopy(encrypted, 0, envelope, iv.length, encrypted.length);
        Arrays.fill(iv, (byte) 0);
        Arrays.fill(encrypted, (byte) 0);
        return envelope;
    }

    private static boolean keyExists(String alias) throws Exception {
        KeyStore keyStore = KeyStore.getInstance(KEYSTORE);
        keyStore.load(null);
        return keyStore.containsAlias(alias);
    }

    private static void deleteAlias(String alias) throws Exception {
        KeyStore keyStore = KeyStore.getInstance(KEYSTORE);
        keyStore.load(null);
        if (keyStore.containsAlias(alias)) keyStore.deleteEntry(alias);
    }
}
