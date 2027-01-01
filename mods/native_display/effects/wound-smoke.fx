Begin Actor
    AutoDestroy=True
    Begin Object Class=SpriteEmitter Name=Smoke
        DrawStyle=PTDS_Darken
        CoordinateSystem=PTCS_Independent
        MaxParticles=5
        InitialParticlesPerSecond=9.0
        AutomaticInitialSpawning=False
        RespawnDeadParticles=False
        AutoDestroy=True
        AlphaTest=False
        ZTest=True
        ZWrite=False
        UseColorScale=False
        ColorMultiplierRange=(X=(Min=0.75,Max=0.95),Y=(Min=0.75,Max=0.95),Z=(Min=0.75,Max=0.95))
        FadeIn=True
        FadeInEndTime=0.15
        FadeOut=True
        FadeOutStartTime=0.45
        LifetimeRange=(Min=1.10,Max=1.70)
        StartLocationShape=PTLS_Box
        StartLocationRange=(X=(Min=-2.0,Max=2.0),Y=(Min=-2.0,Max=2.0),Z=(Min=0.0,Max=3.0))
        StartVelocityRange=(X=(Min=-5.0,Max=5.0),Y=(Min=-5.0,Max=5.0),Z=(Min=26.0,Max=40.0))
        Acceleration=(X=0.0,Y=0.0,Z=6.0)
        SpinParticles=True
        SpinsPerSecondRange=(X=(Min=-0.12,Max=0.12))
        StartSpinRange=(X=(Min=0.0,Max=1.0))
        UniformSize=True
        StartSizeRange=(X=(Min=9.0,Max=13.0))
        UseSizeScale=True
        UseRegularSizeScale=False
        SizeScale=(RelativeTime=0.0,RelativeSize=0.6)
        SizeScale=(RelativeTime=1.0,RelativeSize=3.2)
    End Object
End Actor
