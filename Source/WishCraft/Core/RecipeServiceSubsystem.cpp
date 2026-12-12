#include "Core/RecipeServiceSubsystem.h"

#include "Abilities/RecipeTypes.h"
#include "Core/RecipeSettings.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Paths.h"

namespace
{
	// Where a relative path in config is measured from. The editor measures from the project; a package has no
	// project directory, so it measures from the folder holding the executable, which is where the service ships.
	FString RecipeServiceBaseDir()
	{
#if WITH_EDITOR
		return FPaths::ProjectDir();
#else
		return FPaths::GetPath(FPlatformProcess::ExecutablePath()) + TEXT("/");
#endif
	}

	// A relative path in config is relative to the project, not to the editor's own working directory.
	FString RecipeServiceResolvePath(const FString& Path)
	{
		return FPaths::IsRelative(Path) ? FPaths::ConvertRelativePathToFull(RecipeServiceBaseDir(), Path) : Path;
	}

	// PIE creates one GameInstance per local player, so two of these subsystems can exist in one process. The handle
	// and the claim live out here so only one service is ever launched, whichever instance asks first.
	struct FRecipeServiceProcess
	{
		FProcHandle Handle;
		bool bClaimed = false;
	};

	FRecipeServiceProcess& RecipeServiceProcess()
	{
		static FRecipeServiceProcess Process;
		return Process;
	}
}

void URecipeServiceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	const FString ServiceURL = URecipeSettings::Get().RecipeServiceURL;
	if (ServiceURL.IsEmpty())
	{
		return;
	}

	// Derived from the endpoint rather than configured twice, so the port lives in one place.
	HealthURL = ServiceURL;
	int32 LastSlash = INDEX_NONE;
	if (HealthURL.FindLastChar(TEXT('/'), LastSlash))
	{
		HealthURL.LeftInline(LastSlash);
	}
	HealthURL += TEXT("/health");

	// Ask before launching anything: a service left behind by a crashed session still holds the port, and a second
	// one would fail to bind while the game quietly talked to the survivor.
	QueryHealth();
}

void URecipeServiceSubsystem::Deinitialize()
{
	ShutdownService();
	Super::Deinitialize();
}

void URecipeServiceSubsystem::StartService()
{
	bStartRequested = true;
	bLaunchAttempted = false;

	if (bServiceReady)
	{
		// Nothing here will change state, so answer now: a caller waiting on the delegate would otherwise wait for
		// a probe that has nothing to report.
		OnServiceStateChanged.Broadcast(true);
		return;
	}

	if (!bHealthInFlight)
	{
		QueryHealth();
	}
}

void URecipeServiceSubsystem::StopService()
{
	ShutdownService();
}

bool URecipeServiceSubsystem::IsServiceAvailable() const
{
	if (bServiceReady)
	{
		return true;
	}

	const FString Configured = URecipeSettings::Get().RecipeServiceExecutable;
	if (Configured.IsEmpty())
	{
		return false;
	}

	// cmd.exe accepts any path, so a launcher missing next to the executable still starts a process and reports a valid
	// handle. Only the file check tells "starts in a moment" apart from "was never shipped", which is a package without
	// Tools. Measured from the same base dir LaunchService uses, so both agree.
	return FPaths::FileExists(RecipeServiceResolvePath(Configured));
}

void URecipeServiceSubsystem::QueryHealth()
{
	if (HealthURL.IsEmpty() || bHealthInFlight)
	{
		return;
	}

	bHealthInFlight = true;

	const FHttpRequestRef Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(HealthURL);
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(2.f);

	TWeakObjectPtr<URecipeServiceSubsystem> WeakThis(this);
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis](FHttpRequestPtr, FHttpResponsePtr Response, bool)
		{
			if (URecipeServiceSubsystem* Self = WeakThis.Get())
			{
				Self->HandleHealthResponse(Response.IsValid() && Response->GetResponseCode() == 200);
			}
		});

	Request->ProcessRequest();
}

void URecipeServiceSubsystem::HandleHealthResponse(bool bAnswered)
{
	bHealthInFlight = false;

	if (bAnswered)
	{
		bServiceReady = true;
		UE_LOG(LogRecipe, Log, TEXT("Composition service answering %s."), *HealthURL);
		OnServiceStateChanged.Broadcast(true);
		return;
	}

	if (bServiceReady)
	{
		UE_LOG(LogRecipe, Warning, TEXT("Composition service stopped answering %s."), *HealthURL);
		bServiceReady = false;
		return;
	}

	// Only StartService launches anything, so playing straight into the arena leaves the service to the developer.
	if (bStartRequested && !bLaunchAttempted)
	{
		LaunchService();
	}
}

void URecipeServiceSubsystem::LaunchService()
{
	bLaunchAttempted = true;

	const URecipeSettings& Settings = URecipeSettings::Get();
	if (Settings.RecipeServiceExecutable.IsEmpty())
	{
		UE_LOG(LogRecipe, Warning, TEXT("No composition service is running and none is configured to start; ")
			TEXT("a rule the phrase book cannot name will fall back to the keyword parser."));
		OnServiceStateChanged.Broadcast(false);
		return;
	}

	FString Executable = RecipeServiceResolvePath(Settings.RecipeServiceExecutable);
	FString Arguments = Settings.RecipeServiceArguments;

	// CreateProc cannot run a .bat itself, so a script goes through cmd. That keeps the launch command in the
	// script, where it can still be run by hand.
	if (Executable.EndsWith(TEXT(".bat")) || Executable.EndsWith(TEXT(".cmd")))
	{
		Arguments = FString::Printf(TEXT("/c \"%s\" %s"), *Executable, *Arguments);
		Executable = FPlatformMisc::GetEnvironmentVariable(TEXT("COMSPEC"));
		if (Executable.IsEmpty())
		{
			Executable = TEXT("cmd.exe");
		}
	}

	const FString WorkingDirectory = Settings.RecipeServiceWorkingDirectory.IsEmpty()
		? RecipeServiceBaseDir()
		: RecipeServiceResolvePath(Settings.RecipeServiceWorkingDirectory);

	// A second world in this process waits for the first one's process rather than launching a rival for the port.
	if (!RecipeServiceProcess().bClaimed)
	{
		uint32 ProcessId = 0;
		RecipeServiceProcess().Handle = FPlatformProcess::CreateProc(
			*Executable, Arguments.IsEmpty() ? nullptr : *Arguments,
			/*bLaunchDetached*/ false, /*bLaunchHidden*/ true, /*bLaunchReallyHidden*/ true,
			&ProcessId, 0, *WorkingDirectory, nullptr, nullptr);

		if (!RecipeServiceProcess().Handle.IsValid())
		{
			UE_LOG(LogRecipe, Error, TEXT("Could not start %s."), *Executable);
			OnServiceStateChanged.Broadcast(false);
			return;
		}

		RecipeServiceProcess().bClaimed = true;
		UE_LOG(LogRecipe, Log, TEXT("Started the composition service (pid %u), waiting up to %.0fs for %s."),
			ProcessId, Settings.RecipeServiceStartupTimeout, *HealthURL);
	}

	SecondsWaited = 0.f;
	PollHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &ThisClass::PollStartup), 0.5f);
}

bool URecipeServiceSubsystem::PollStartup(float DeltaSeconds)
{
	if (bServiceReady)
	{
		UE_LOG(LogRecipe, Log, TEXT("Composition service ready after %.1fs."), SecondsWaited);
		PollHandle.Reset();
		return false;
	}

	SecondsWaited += DeltaSeconds;

	// The model imports torch and loads its checkpoint on startup, so this wait is seconds long and the game must
	// keep running through it; requests made before it ends fall back on their own.
	if (SecondsWaited > URecipeSettings::Get().RecipeServiceStartupTimeout)
	{
		UE_LOG(LogRecipe, Error, TEXT("Composition service did not answer %s within %.0fs; typed rules will fall ")
			TEXT("back to the keyword parser."), *HealthURL, SecondsWaited);
		OnServiceStateChanged.Broadcast(false);
		PollHandle.Reset();
		return false;
	}

	QueryHealth();
	return true;
}

void URecipeServiceSubsystem::ShutdownService()
{
	if (PollHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PollHandle);
		PollHandle.Reset();
	}

	bServiceReady = false;
	bStartRequested = false;
	bLaunchAttempted = false;

	// Only a service this run started is stopped. One that was already answering belongs to whoever started it.
	FRecipeServiceProcess& Process = RecipeServiceProcess();
	if (!Process.Handle.IsValid())
	{
		return;
	}

	UE_LOG(LogRecipe, Log, TEXT("Stopping the composition service."));
	FPlatformProcess::TerminateProc(Process.Handle, /*KillTree*/ true);
	FPlatformProcess::CloseProc(Process.Handle);
	Process.Handle.Reset();
	Process.bClaimed = false;
}
