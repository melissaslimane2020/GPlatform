# Integration Guide

Integrate one consumer at a time. First map the consumer's current implementation and call paths; then define an adapter or migration boundary; finally replace duplicate behavior only after parity tests pass.

Expected consumers include Runtime Loop, ECS/Scene Runtime, Rendering, Physics, Animation, Character Creator, Asset Pipeline, Audio, Networking, Android Runtime, Desktop Runtime, and Editor Runtime.

Core must remain unaware of consumer-specific data models. Integration tests must prove that the consumer actually invokes the Core service; a Gradle dependency alone is not integration.
