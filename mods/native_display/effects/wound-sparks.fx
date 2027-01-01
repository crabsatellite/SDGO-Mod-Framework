Begin Actor
    AutoDestroy=True
    Begin Object Class=SpriteEmitter Name=Arc
        DrawStyle=PTDS_Translucent
        CoordinateSystem=PTCS_Independent
        MaxParticles=5
        InitialParticlesPerSecond=22.0
        AutomaticInitialSpawning=False
        RespawnDeadParticles=False
        AutoDestroy=True
        AlphaTest=False
        ZTest=True
        ZWrite=False
        ColorMultiplierRange=(X=(Min=0.45,Max=0.60),Y=(Min=0.70,Max=0.85),Z=(Min=1.0,Max=1.0))
        FadeOut=True
        FadeOutStartTime=0.05
        LifetimeRange=(Min=0.07,Max=0.15)
        StartLocationRange=(X=(Min=-5.0,Max=5.0),Y=(Min=-5.0,Max=5.0),Z=(Min=-5.0,Max=5.0))
        SpinParticles=True
        StartSpinRange=(X=(Min=0.0,Max=1.0))
        UniformSize=True
        StartSizeRange=(X=(Min=12.0,Max=24.0))
        TextureUSubdivisions=3
        TextureVSubdivisions=3
        UseRandomSubdivision=True
    End Object
    Begin Object Class=SpriteEmitter Name=Ember
        DrawStyle=PTDS_Translucent
        CoordinateSystem=PTCS_Independent
        MaxParticles=9
        InitialParticlesPerSecond=120.0
        AutomaticInitialSpawning=False
        RespawnDeadParticles=False
        AutoDestroy=True
        AlphaTest=False
        ZTest=True
        ZWrite=False
        ColorMultiplierRange=(X=(Min=1.0,Max=1.0),Y=(Min=0.72,Max=0.86),Z=(Min=0.35,Max=0.50))
        FadeOut=True
        FadeOutStartTime=0.20
        LifetimeRange=(Min=0.30,Max=0.65)
        StartVelocityRange=(X=(Min=-55.0,Max=55.0),Y=(Min=-55.0,Max=55.0),Z=(Min=5.0,Max=75.0))
        Acceleration=(X=0.0,Y=0.0,Z=-190.0)
        UniformSize=True
        StartSizeRange=(X=(Min=1.3,Max=2.6))
    End Object
End Actor
