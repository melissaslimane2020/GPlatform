package com.gplatform.configuration;

import android.security.keystore.KeyProperties;
import androidx.test.ext.junit.runners.AndroidJUnit4;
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
import static org.junit.Assert.assertFalse;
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
    private static final String KEY_ALIAS_V1 = "gplatform.configuration.secret.v1";
    private static final String KEY_ALIAS_V2 = "gplatform.configuration.secret.v2";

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

        byte[] protectedBytes = ConfigurationSecretBridge.protect(
                InstrumentationRegistry.getInstrumentation().getTargetContext(), plaintext);

        assertTrue("AES-GCM envelope must include IV and authentication tag",
                protectedBytes.length > 12 + 16);
        assertArrayEquals("protect must wipe the supplied plaintext buffer",
                new byte[expected.length], plaintext);

        byte[] recovered = ConfigurationSecretBridge.unprotect(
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
    public void rejectsCiphertextTampering() throws Exception {
        byte[] plaintext = "tamper-detection".getBytes(StandardCharsets.UTF_8);
        byte[] protectedBytes = ConfigurationSecretBridge.protect(
                InstrumentationRegistry.getInstrumentation().getTargetContext(), plaintext);
        protectedBytes[protectedBytes.length - 1] ^= 0x01;
        try {
            assertThrows(GeneralSecurityException.class, () ->
                    ConfigurationSecretBridge.unprotect(
                            InstrumentationRegistry.getInstrumentation().getTargetContext(),
                            protectedBytes, KEY_ALIAS_V2));
        } finally {
            Arrays.fill(protectedBytes, (byte) 0);
        }
    }

    @Test
    public void rejectsUnknownAliasAndMissingHistoricalKey() throws Exception {
        byte[] plaintext = "alias-validation".getBytes(StandardCharsets.UTF_8);
        byte[] protectedBytes = ConfigurationSecretBridge.protect(
                InstrumentationRegistry.getInstrumentation().getTargetContext(), plaintext);
        try {
            assertThrows(GeneralSecurityException.class, () ->
                    ConfigurationSecretBridge.unprotect(
                            InstrumentationRegistry.getInstrumentation().getTargetContext(),
                            protectedBytes, "caller-controlled-alias"));
            assertThrows(GeneralSecurityException.class, () ->
                    ConfigurationSecretBridge.unprotect(
                            InstrumentationRegistry.getInstrumentation().getTargetContext(),
                            protectedBytes, KEY_ALIAS_V1));
        } finally {
            Arrays.fill(protectedBytes, (byte) 0);
        }
    }

    @Test
    public void failsClosedWhenRequiredKeystoreKeyIsDeleted() throws Exception {
        byte[] plaintext = "deleted-key".getBytes(StandardCharsets.UTF_8);
        byte[] protectedBytes = ConfigurationSecretBridge.protect(
                InstrumentationRegistry.getInstrumentation().getTargetContext(), plaintext);
        deleteAlias(KEY_ALIAS_V2);
        try {
            assertThrows(GeneralSecurityException.class, () ->
                    ConfigurationSecretBridge.unprotect(
                            InstrumentationRegistry.getInstrumentation().getTargetContext(),
                            protectedBytes, KEY_ALIAS_V2));
        } finally {
            Arrays.fill(protectedBytes, (byte) 0);
        }
    }

    private static void deleteAlias(String alias) throws Exception {
        KeyStore keyStore = KeyStore.getInstance(KEYSTORE);
        keyStore.load(null);
        if (keyStore.containsAlias(alias)) keyStore.deleteEntry(alias);
    }
}
