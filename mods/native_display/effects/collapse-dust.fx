Begin Actor
    AutoDestroy=True
    Begin Object Class=SpriteEmitter Name=Shade
        DrawStyle=PTDS_Darken
        CoordinateSystem=PTCS_Independent
        MaxParticles=5
        InitialParticlesPerSecond=40.0
        AutomaticInitialSpawning=False
        RespawnDeadParticles=False
        AutoDestroy=True
        AlphaTest=False
        ZTest=True
        ZWrite=False
        UseColorScale=False
        ColorMultiplierRange=(X=(Min=0.38,Max=0.50),Y=(Min=0.38,Max=0.50),Z=(Min=0.40,Max=0.52))
        FadeIn=True
        FadeInEndTime=0.20
        FadeOut=True
        FadeOutStartTime=0.70
        LifetimeRange=(Min=2.20,Max=3.80)
        StartLocationShape=PTLS_Box
        StartLocationRange=(X=(Min=-12.0,Max=12.0),Y=(Min=-12.0,Max=12.0),Z=(Min=16.0,Max=26.0))
        StartVelocityRange=(X=(Min=-16.0,Max=16.0),Y=(Min=-16.0,Max=16.0),Z=(Min=14.0,Max=24.0))
        Acceleration=(X=0.0,Y=0.0,Z=-1.0)
        SpinParticles=True
        SpinsPerSecondRange=(X=(Min=-0.12,Max=0.12))
        StartSpinRange=(X=(Min=0.0,Max=1.0))
        UniformSize=True
        StartSizeRange=(X=(Min=14.0,Max=24.0))
        UseSizeScale=True
        UseRegularSizeScale=False
        SizeScale=(RelativeTime=0.0,RelativeSize=0.6)
        SizeScale=(RelativeTime=1.0,RelativeSize=2.2)
    End Object
    Begin Object Class=SpriteEmitter Name=Dust
        DrawStyle=PTDS_Brighten
        CoordinateSystem=PTCS_Independent
        MaxParticles=8
        InitialParticlesPerSecond=40.0
        AutomaticInitialSpawning=False
        RespawnDeadParticles=False
        AutoDestroy=True
        AlphaTest=False
        ZTest=True
        ZWrite=False
        UseColorScale=False
        ColorMultiplierRange=(X=(Min=0.30,Max=0.40),Y=(Min=0.27,Max=0.36),Z=(Min=0.23,Max=0.31))
        FadeIn=True
        FadeInEndTime=0.20
        FadeOut=True
        FadeOutStartTime=0.70
        LifetimeRange=(Min=2.20,Max=3.80)
        StartLocationShape=PTLS_Box
        StartLocationRange=(X=(Min=-12.0,Max=12.0),Y=(Min=-12.0,Max=12.0),Z=(Min=16.0,Max=26.0))
        StartVelocityRange=(X=(Min=-16.0,Max=16.0),Y=(Min=-16.0,Max=16.0),Z=(Min=14.0,Max=24.0))
        Acceleration=(X=0.0,Y=0.0,Z=-1.0)
        SpinParticles=True
        SpinsPerSecondRange=(X=(Min=-0.12,Max=0.12))
        StartSpinRange=(X=(Min=0.0,Max=1.0))
        UniformSize=True
        StartSizeRange=(X=(Min=14.0,Max=24.0))
        UseSizeScale=True
        UseRegularSizeScale=False
        SizeScale=(RelativeTime=0.0,RelativeSize=0.6)
        SizeScale=(RelativeTime=1.0,RelativeSize=2.2)
    End Object
End Actor
